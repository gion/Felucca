/* SPDX-License-Identifier: GPL-3.0-only
 * PENTARCADE music: the scale (which keys are "in"), lanes (the in-scale keys, low to high: a pitch is a height),
 * notes with timed releases, chords, and an 8th-note step clock. */
#define PA_KEYS 27u
#define PA_KEY0 53u                      /* key 0 = F3 */

enum { SC_BLACK, SC_CPENTA, SC_CMAJOR, SC_COUNT };
static const char *const SC_NAME[SC_COUNT] = {"BLACK KEYS", "C PENTATONIC", "C MAJOR"};
static const char *const PA_NOTE[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

typedef struct {
    uint8_t id, n, base, major, root;    /* lanes, the lane of the root near the middle, 7-note scale, root pc */
    uint8_t key[16];                     /* lane -> key */
    uint16_t mask;                       /* pitch classes in the scale (bit = pc) */
} pa_scale_t;
static pa_scale_t pa_sc;

static uint32_t pa_rng = 0x1234567u;
static uint32_t pa_rand(void)
{
    pa_rng ^= pa_rng << 13;
    pa_rng ^= pa_rng >> 17;
    pa_rng ^= pa_rng << 5;
    return pa_rng;
}
static int32_t pa_rnd(int32_t n) { return n > 0 ? (int32_t)(pa_rand() % (uint32_t)n) : 0; }
static int32_t pa_clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static int32_t pa_abs(int32_t v) { return v < 0 ? -v : v; }

static uint32_t pa_pc(uint32_t k) { return (PA_KEY0 + k) % 12u; }
static int pa_black(uint32_t k) { uint32_t p = pa_pc(k); return p == 1 || p == 3 || p == 6 || p == 8 || p == 10; }

static void pa_scale_set(uint32_t id)
{
    const uint16_t PENTA = (1u << 0) | (1u << 2) | (1u << 4) | (1u << 7) | (1u << 9);
    const uint16_t MAJOR = (uint16_t)(PENTA | (1u << 5) | (1u << 11));
    uint32_t k, root_key;
    pa_sc.id = (uint8_t)id;
    pa_sc.root = id == SC_BLACK ? 6u : 0u;
    pa_sc.major = id == SC_CMAJOR;
    {
        uint16_t rel = pa_sc.major ? MAJOR : PENTA;
        pa_sc.mask = (uint16_t)(((rel << pa_sc.root) | (rel >> (12u - pa_sc.root))) & 0xFFFu);
    }
    root_key = id == SC_BLACK ? 13u : 7u;     /* F#4 / C4 */
    pa_sc.n = 0;
    for (k = 0; k < PA_KEYS && pa_sc.n < 16u; k++)
        if ((pa_sc.mask >> pa_pc(k)) & 1u) {
            if (k == root_key)
                pa_sc.base = pa_sc.n;
            pa_sc.key[pa_sc.n++] = (uint8_t)k;
        }
}

static int pa_in_scale(uint32_t k) { return (int)((pa_sc.mask >> pa_pc(k)) & 1u); }

static int32_t pa_lane_of_key(uint32_t k)       /* -1: not a scale key */
{
    uint32_t l;
    for (l = 0; l < pa_sc.n; l++)
        if (pa_sc.key[l] == k)
            return (int32_t)l;
    return -1;
}

static int32_t pa_near_lane(uint32_t k)
{
    uint32_t l, best = 0;
    int32_t d = 99;
    for (l = 0; l < pa_sc.n; l++)
        if (pa_abs((int32_t)pa_sc.key[l] - (int32_t)k) < d) {
            d = pa_abs((int32_t)pa_sc.key[l] - (int32_t)k);
            best = l;
        }
    return (int32_t)best;
}

/* pentatonic degree (0 = root, 5 = root an octave up) -> lane: the tunes are written once, in pentatonic degrees */
static int32_t pa_deg_lane(int32_t d)
{
    static const int8_t MAJ[5] = {0, 1, 2, 4, 5};
    int32_t o = d >= 0 ? d / 5 : -((-d + 4) / 5), r = d - o * 5;
    return pa_clamp((int32_t)pa_sc.base + (pa_sc.major ? o * 7 + MAJ[r] : o * 5 + r), 0, (int32_t)pa_sc.n - 1);
}

static uint32_t pa_lane_note(int32_t l) { return PA_KEY0 + pa_sc.key[pa_clamp(l, 0, (int32_t)pa_sc.n - 1)]; }

/* ---- notes: what the game holds, and timed releases */
static uint32_t pa_now;
static uint32_t pa_held[PA_NCH][4];
static struct { uint32_t t; uint8_t ch, note; } pa_offq[48];
static uint32_t pa_noff;

static void pa_note_off(uint32_t ch, uint32_t note)
{
    if ((pa_held[ch][note >> 5] >> (note & 31u)) & 1u) {
        pa_held[ch][note >> 5] &= ~(1u << (note & 31u));
        pa_host_note(ch, note, 0);
    }
}

static void pa_note(uint32_t ch, uint32_t note, uint32_t vel, uint32_t dur_ms)
{
    note &= 127u;
    pa_note_off(ch, note);                       /* (a retrigger) */
    pa_held[ch][note >> 5] |= 1u << (note & 31u);
    pa_host_note(ch, note, vel);
    if (pa_noff < 48u) {
        pa_offq[pa_noff].t = pa_now + dur_ms;
        pa_offq[pa_noff].ch = (uint8_t)ch;
        pa_offq[pa_noff].note = (uint8_t)note;
        pa_noff++;
    }
}

static void pa_notes_tick(void)
{
    uint32_t i = 0;
    while (i < pa_noff)
        if ((int32_t)(pa_now - pa_offq[i].t) >= 0) {
            pa_note_off(pa_offq[i].ch, pa_offq[i].note);
            pa_offq[i] = pa_offq[--pa_noff];
        } else
            i++;
}

void pa_all_off(void)
{
    uint32_t ch, n;
    for (ch = 0; ch < PA_NCH; ch++)
        for (n = 0; n < 128u; n++)
            pa_note_off(ch, n);
    pa_noff = 0;
}

static void pa_drum(uint32_t note, uint32_t vel) { pa_note(PA_CH_DRUM, note, vel, 60); }

/* ---- chords: degree in the scale's major key; tones as pitch classes, root third fifth */
typedef struct { uint8_t pc[3]; char name[4]; } pa_chord_t;
static pa_chord_t pa_chord(uint32_t semis, int minor)
{
    pa_chord_t c;
    uint32_t r = (pa_sc.root + semis) % 12u, i = 0;
    const char *n = PA_NOTE[r];
    c.pc[0] = (uint8_t)r;
    c.pc[1] = (uint8_t)((r + (minor ? 3u : 4u)) % 12u);
    c.pc[2] = (uint8_t)((r + 7u) % 12u);
    while (n[i] && i < 2u) { c.name[i] = n[i]; i++; }
    if (minor) c.name[i++] = 'm';
    c.name[i] = 0;
    return c;
}

static void pa_play_chord(const pa_chord_t *c, uint32_t vel, uint32_t dur)
{
    uint32_t i;
    for (i = 0; i < 3u; i++)                     /* close voicing from E3 up */
        pa_note(PA_CH_PAD, 52u + (c->pc[i] + 8u) % 12u, vel, dur);
    pa_note(PA_CH_BASS, 36u + c->pc[0], vel, dur / 2u);
}

/* ---- the 8th-note clock: steps since t0 at bpm */
typedef struct { uint32_t t0, bpm, done; } pa_clock_t;
static void pa_clock_start(pa_clock_t *c, uint32_t bpm) { c->t0 = pa_now; c->bpm = bpm; c->done = 0; }
static uint32_t pa_clock_pos(const pa_clock_t *c)          /* 8ths since start, x256 */
{
    uint32_t e = pa_now - c->t0;                         /* (no 64-bit division on the FM-1: split) */
    return (e / 3750u) * c->bpm * 32u + (e % 3750u) * c->bpm * 32u / 3750u;
}
static int pa_clock_step(pa_clock_t *c, uint32_t *step)    /* 1 and the step number for each new 8th */
{
    uint32_t now = pa_clock_pos(c) >> 8;
    if (c->done > now)
        return 0;
    *step = c->done++;
    return 1;
}
static uint32_t pa_beat_ms(const pa_clock_t *c) { return 60000u / c->bpm; }

/* a basic groove for one 8th step (bar of 8 steps) */
static void pa_groove(uint32_t s, uint32_t vel)
{
    uint32_t b = s & 7u;
    if (b == 0 || b == 4)
        pa_drum(PA_KICK, vel);
    if (b == 2 || b == 6)
        pa_drum(PA_SNARE, vel * 3u / 4u);
    pa_drum(PA_HAT, (b & 1u) ? vel / 3u : vel / 2u);
}

/* ---- the mini keyboard every game shows: 27 keys, 4 px each */
#define PA_KBX 6
#define PA_KBY 113
static uint32_t pa_keys_down;

static void pa_minikb(uint32_t target, uint32_t blink)
{
    uint32_t k;
    pa_rect(0, PA_KBY - 1, PA_W, PA_H - PA_KBY + 1, C_BLACK);
    for (k = 0; k < PA_KEYS; k++) {
        uint32_t c, x = PA_KBX + k * 4u;
        int b = pa_black(k), in = pa_in_scale(k);
        c = b ? (in ? C_BLUE : C_NAVY) : (in ? C_WHITE : C_DGREY);
        if (((target >> k) & 1u) && blink)
            c = C_ORANGE;
        if ((pa_keys_down >> k) & 1u)
            c = in ? C_LIME : C_RED;
        pa_rect((int32_t)x, b ? PA_KBY : PA_KBY + 2, 3, b ? 5 : 5, c);
    }
}

/* the lanes' heights on a play field */
static int32_t pa_lane_y(int32_t l, int32_t top, int32_t bot)
{
    return pa_sc.n > 1u ? bot - l * (bot - top) / ((int32_t)pa_sc.n - 1) : (top + bot) / 2;
}

static uint32_t pa_lane_col(int32_t l)
{
    static const uint8_t R[8] = {C_RED, C_ORANGE, C_YELLOW, C_LIME, C_BLUE, C_LAV, C_PINK, C_PEACH};
    return R[(uint32_t)l % 8u];
}
