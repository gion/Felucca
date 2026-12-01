/* SPDX-License-Identifier: GPL-3.0-only
 * PENTARCADE graphics: a 120x120 indexed frame (16 colours), shown at 2x. pa_present sends only the 16x16 tiles
 * that changed since the last frame (a hash per tile), as horizontal runs, from two alternating strip buffers:
 * the FM-1's panel takes ~1.3 ms per 1 KB over SPI, so a mostly still screen costs little. */
#define PA_W 120
#define PA_H 120
#define PA_TW 15                         /* tiles per row (8x8 low-res = 16x16 on the panel) */
#define PA_NT (PA_TW * PA_TW)

#ifndef PA_BIG
#define PA_BIG                           /* the FM-1: __attribute__((section(".pool"))), its .bss is tight */
#endif
static uint8_t pa_fb[PA_W * PA_H] PA_BIG;
static uint32_t pa_th[PA_NT] PA_BIG;
static uint16_t pa_strip[2][240 * 8] PA_BIG;     /* half a tile row per transfer */
static uint8_t pa_strip_sel;

/* PICO-8-like palette, RGB565; PA_SWAP565: byte-swapped as the FM-1's ST7789 DMA wants it */
#ifdef PA_SWAP565
#define PA_C(v) (uint16_t)((((v) & 0xFFu) << 8) | ((v) >> 8))
#else
#define PA_C(v) (uint16_t)(v)
#endif
static const uint16_t PA_PAL[16] = {
    PA_C(0x0000), PA_C(0x194A), PA_C(0x792A), PA_C(0x042A), PA_C(0xAA86), PA_C(0x5AA9), PA_C(0xC618), PA_C(0xFF9D),
    PA_C(0xF809), PA_C(0xFD00), PA_C(0xFF64), PA_C(0x0726), PA_C(0x2D7F), PA_C(0x83B3), PA_C(0xFBB5), PA_C(0xFE75)};
enum { C_BLACK, C_NAVY, C_PLUM, C_GREEN, C_BROWN, C_DGREY, C_LGREY, C_WHITE,
       C_RED, C_ORANGE, C_YELLOW, C_LIME, C_BLUE, C_LAV, C_PINK, C_PEACH };

static void pa_cls(uint32_t c)
{
    uint32_t i;
    for (i = 0; i < PA_W * PA_H; i++)
        pa_fb[i] = (uint8_t)c;
}

static void pa_pset(int32_t x, int32_t y, uint32_t c)
{
    if ((uint32_t)x < PA_W && (uint32_t)y < PA_H)
        pa_fb[y * PA_W + x] = (uint8_t)c;
}

static void pa_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c)
{
    int32_t i, j;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > PA_W) w = PA_W - x;
    if (y + h > PA_H) h = PA_H - y;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            pa_fb[(y + j) * PA_W + x + i] = (uint8_t)c;
}

static void pa_frame(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c)
{
    pa_rect(x, y, w, 1, c);
    pa_rect(x, y + h - 1, w, 1, c);
    pa_rect(x, y, 1, h, c);
    pa_rect(x + w - 1, y, 1, h, c);
}

static void pa_disc(int32_t cx, int32_t cy, int32_t r, uint32_t c)
{
    int32_t x, y;
    for (y = -r; y <= r; y++)
        for (x = -r; x <= r; x++)
            if (x * x + y * y <= r * r + r)
                pa_pset(cx + x, cy + y, c);
}

/* 8x8 one-bit sprite, bit 7 = left; scale 1 or more */
static void pa_spr(int32_t x, int32_t y, const uint8_t *rows, uint32_t c, int32_t s)
{
    int32_t i, j;
    for (j = 0; j < 8; j++)
        for (i = 0; i < 8; i++)
            if ((rows[j] >> (7 - i)) & 1u)
                pa_rect(x + i * s, y + j * s, s, s, c);
}

/* 3x5 font: one octal digit per row, the top row first (bit 2 = left column) */
static const uint16_t PA_FONT_AZ[26] = {
    025755, 065656, 034443, 065556, 074647, 074644, 034553, 055755, 072227, 011152, 055655, 044447, 057755,
    065555, 025552, 065644, 025563, 065655, 034216, 072222, 055553, 055522, 055775, 055255, 055222, 071247};
static const uint16_t PA_FONT_09[10] = {075557, 026227, 061247, 061216, 055711, 074616, 034757, 071222, 075757,
                                        075716};
static uint16_t pa_glyph(char ch)
{
    if (ch == 'm') return 006755;        /* minor chords: a small m */
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    if (ch >= 'A' && ch <= 'Z') return PA_FONT_AZ[ch - 'A'];
    if (ch >= '0' && ch <= '9') return PA_FONT_09[ch - '0'];
    switch (ch) {
    case ':': return 002020;
    case '.': return 000002;
    case '!': return 022202;
    case '?': return 061202;
    case '-': return 000700;
    case '+': return 002720;
    case '/': return 011244;
    case '>': return 042124;
    case '<': return 012421;
    case '#': return 037276;
    case '\'': return 022000;
    case '*': return 032266;          /* a note */
    case '@': return 000000;          /* (a heart is drawn by pa_heart) */
    default: return 0;
    }
}

static int32_t pa_text_w(const char *s, int32_t pa_sc)
{
    int32_t n = 0;
    while (s[n])
        n++;
    return n ? (n * 4 - 1) * pa_sc : 0;
}

static void pa_text(int32_t x, int32_t y, const char *s, uint32_t c, int32_t pa_sc)
{
    for (; *s; s++, x += 4 * pa_sc) {
        uint16_t g = pa_glyph(*s);
        int32_t r, b;
        for (r = 0; r < 5; r++)
            for (b = 0; b < 3; b++)
                if ((g >> ((4 - r) * 3 + (2 - b))) & 1u)
                    pa_rect(x + b * pa_sc, y + r * pa_sc, pa_sc, pa_sc, c);
    }
}

static void pa_text_c(int32_t cx, int32_t y, const char *s, uint32_t c, int32_t pa_sc)
{
    pa_text(cx - pa_text_w(s, pa_sc) / 2, y, s, c, pa_sc);
}

static void pa_text_sh(int32_t x, int32_t y, const char *s, uint32_t c, int32_t pa_sc)   /* with a shadow */
{
    pa_text(x + 1, y + 1, s, C_BLACK, pa_sc);
    pa_text(x, y, s, c, pa_sc);
}

static void pa_heart(int32_t x, int32_t y, uint32_t c)
{
    static const uint8_t H[5] = {0x50, 0xF8, 0xF8, 0x70, 0x20};
    int32_t i, j;
    for (j = 0; j < 5; j++)
        for (i = 0; i < 5; i++)
            if ((H[j] >> (7 - i)) & 1u)
                pa_pset(x + i, y + j, c);
}

static void pa_itoa(char *b, int32_t v)
{
    char t[12];
    int32_t n = 0, i = 0;
    if (v < 0) { b[i++] = '-'; v = -v; }
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n)
        b[i++] = t[--n];
    b[i] = 0;
}

static void pa_strcat(char *d, const char *s)
{
    while (*d) d++;
    while ((*d++ = *s++) != 0)
        ;
}

static uint32_t pa_tile_hash(uint32_t tx, uint32_t ty)
{
    const uint8_t *p = pa_fb + ty * 8u * PA_W + tx * 8u;
    uint32_t h = 2166136261u, r, i;
    for (r = 0; r < 8u; r++, p += PA_W)
        for (i = 0; i < 8u; i++)
            h = (h ^ p[i]) * 16777619u;
    return h | 1u;                       /* (0: never drawn) */
}

static uint32_t pa_present(int full)
{
    uint32_t ty, tx, bytes = 0;
    if (full)
        for (tx = 0; tx < PA_NT; tx++)
            pa_th[tx] = 0;
    for (ty = 0; ty < PA_TW; ty++) {
        uint32_t dirty = 0;
        for (tx = 0; tx < PA_TW; tx++) {
            uint32_t h = pa_tile_hash(tx, ty);
            if (h != pa_th[ty * PA_TW + tx]) {
                pa_th[ty * PA_TW + tx] = h;
                dirty |= 1u << tx;
            }
        }
        tx = 0;
        while (tx < PA_TW) {
            uint32_t start, w, row, col, half;
            uint16_t *buf;
            if (!((dirty >> tx) & 1u)) { tx++; continue; }
            start = tx;
            while (tx < PA_TW && ((dirty >> tx) & 1u))
                tx++;
            w = (tx - start) * 16u;
            for (half = 0; half < 2u; half++) {
                buf = pa_strip[pa_strip_sel];
                pa_strip_sel ^= 1u;
                for (row = 0; row < 8u; row++) {
                    const uint8_t *src = pa_fb + (ty * 8u + half * 4u + row / 2u) * PA_W + start * 8u;
                    uint16_t *dst = buf + row * w;
                    for (col = 0; col < w; col += 2u) {
                        uint16_t c = PA_PAL[src[col >> 1] & 15u];
                        dst[col] = c;
                        dst[col + 1u] = c;
                    }
                }
                pa_host_blit(start * 16u, ty * 16u + half * 8u, w, 8u, buf);
            }
            bytes += w * 32u;
        }
    }
    return bytes;
}
