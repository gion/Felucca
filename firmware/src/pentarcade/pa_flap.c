/* SPDX-License-Identifier: GPL-3.0-only
 * FLAP: the bird's height is the pitch you hold (higher key, higher bird; let go and it sinks). The gates come
 * at the notes of a melody, each gap at its note's height: fly through them and you are playing the tune.
 * First Amazing Grace (public domain), then an endless melody that speeds up. */
#define FL_X 26                          /* the bird's column */
#define FL_TOP 16
#define FL_BOT 104
#define FL_PX8 13                        /* px per 8th note */
#define FL_MAXG 40
#define FL_LEAD 12                       /* 8ths of count-in: two bars of 3/4 */

typedef struct { int8_t deg; uint8_t len; } pa_tn_t;   /* pentatonic degree (C4 = 0, G3 = -2), length in 8ths */
static const pa_tn_t FL_GRACE[] = {
    {-2, 2}, {0, 4}, {2, 1}, {0, 1}, {2, 4}, {1, 2}, {0, 4}, {-1, 2}, {-2, 4}, {-2, 2}, {0, 4}, {2, 1}, {0, 1},
    {2, 4}, {1, 2}, {3, 8}, {2, 2}, {3, 4}, {2, 1}, {3, 1}, {2, 4}, {0, 2}, {-2, 4}, {-1, 2}, {0, 4}, {-1, 2},
    {-2, 4}, {-2, 2}, {0, 4}, {2, 1}, {0, 1}, {2, 4}, {1, 2}, {0, 8}};
#define FL_GRACE_N (sizeof FL_GRACE / sizeof FL_GRACE[0])

static struct {
    pa_clock_t clk;
    int32_t y, vy;                       /* x256 */
    int32_t last_key;                    /* the key that steers, -1 none held */
    int32_t lives, score, combo, best;
    struct { int32_t t8; int8_t lane; uint8_t st; } g[FL_MAXG];   /* st 0 ahead, 1 passed, 2 crashed */
    uint32_t ng;
    int32_t gen_t8, gen_i, gen_lane, endless, round;
    uint32_t over, msg_until, flash_until, wing, bar8;
    char msg[24];
} pa_fl;

static void fl_msg(const char *s, uint32_t ms)
{
    uint32_t i = 0;
    while (s[i] && i < 23u) { pa_fl.msg[i] = s[i]; i++; }
    pa_fl.msg[i] = 0;
    pa_fl.msg_until = pa_now + ms;
}

static void fl_start(void)
{
    uint32_t keep = (uint32_t)pa_fl.best;
    uint8_t *p = (uint8_t *)&pa_fl;
    uint32_t i;
    for (i = 0; i < sizeof pa_fl; i++)
        p[i] = 0;
    pa_fl.best = (int32_t)keep;
    pa_fl.lives = 3;
    pa_fl.last_key = -1;
    pa_fl.y = pa_lane_y((int32_t)pa_sc.base, FL_TOP, FL_BOT) << 8;
    pa_fl.gen_t8 = FL_LEAD;
    pa_fl.gen_lane = (int32_t)pa_sc.base;
    pa_fl.bar8 = 6;                         /* Amazing Grace: 3/4 */
    pa_clock_start(&pa_fl.clk, 76);
    fl_msg("GET READY", 2500);
}

static void fl_gen(void)                 /* gates up to a screen ahead */
{
    int32_t horizon = (int32_t)(pa_clock_pos(&pa_fl.clk) >> 8) + 12;
    while (pa_fl.gen_t8 < horizon && pa_fl.ng < FL_MAXG) {
        int32_t lane, len;
        if (!pa_fl.endless) {
            if (pa_fl.gen_i >= (int32_t)FL_GRACE_N) {       /* the hymn is over: endless, faster */
                pa_fl.endless = 1;
                pa_fl.gen_i = 0;
                pa_fl.gen_t8 += 4;
                continue;
            }
            lane = pa_deg_lane(FL_GRACE[pa_fl.gen_i].deg);
            len = FL_GRACE[pa_fl.gen_i].len;
        } else {
            static const int8_t STEP[8] = {-2, -1, -1, 0, 1, 1, 2, 1};
            static const uint8_t LEN[6] = {2, 2, 2, 4, 1, 1};
            if ((pa_fl.gen_i & 7) == 7) {                    /* every 8th note home: the root */
                lane = (int32_t)pa_sc.base;
                len = 4;
            } else {
                lane = pa_clamp(pa_fl.gen_lane + STEP[pa_rnd(8)], 1, (int32_t)pa_sc.n - 2);
                len = LEN[pa_rnd(6)];
                if (len == 1) len = 2 - (pa_fl.gen_i & 1);   /* (a pair of 8ths) */
            }
        }
        pa_fl.g[pa_fl.ng].t8 = pa_fl.gen_t8;
        pa_fl.g[pa_fl.ng].lane = (int8_t)lane;
        pa_fl.g[pa_fl.ng].st = 0;
        pa_fl.ng++;
        pa_fl.gen_lane = lane;
        pa_fl.gen_t8 += len;
        pa_fl.gen_i++;
    }
}

static int32_t fl_gate_x(int32_t t8)
{
    return FL_X + ((t8 << 8) - (int32_t)pa_clock_pos(&pa_fl.clk)) * FL_PX8 / 256;
}

static int32_t fl_gap(void) { return pa_clamp((FL_BOT - FL_TOP) * 6 / (10 * ((int32_t)pa_sc.n - 1)), 3, 6); }

static void fl_key(uint32_t k, int down)
{
    if (down) {
        pa_fl.last_key = (int32_t)k;
        pa_fl.vy = 0;
    } else if (pa_fl.last_key == (int32_t)k) {
        int32_t j, best = -1;
        for (j = 26; j >= 0; j--)                       /* another key still held steers */
            if ((pa_keys_down >> j) & 1u) { best = j; break; }
        pa_fl.last_key = best;
    }
}

static void fl_button(uint32_t b)
{
    if (b == PA_B_OK && pa_fl.over)
        fl_start();
}

static void fl_tick(uint32_t dt)
{
    uint32_t s, i;
    if (pa_fl.over)
        return;
    while (pa_clock_step(&pa_fl.clk, &s)) {                 /* backing: hats, kick on the bar, the root below */
        uint32_t b = s % pa_fl.bar8;
        pa_drum(PA_HAT, b ? 30 : 50);
        if (b == 0) {
            pa_drum(PA_KICK, 90);
            if (s >= FL_LEAD - 8)
                pa_note(PA_CH_BASS, 36u + pa_sc.root, 80, pa_beat_ms(&pa_fl.clk) * 2u);
            if (s >= FL_LEAD && (s / pa_fl.bar8) % 2u == 0u) {
                pa_note(PA_CH_PAD, 48u + pa_sc.root, 50, pa_beat_ms(&pa_fl.clk) * 5u);
                pa_note(PA_CH_PAD, 55u + pa_sc.root, 50, pa_beat_ms(&pa_fl.clk) * 5u);
            }
        }
        if (s < FL_LEAD && b == 0 && s >= FL_LEAD - 2u * pa_fl.bar8)
            pa_drum(PA_TOM, 70);
    }
    fl_gen();
    {   /* the bird: to the held key's lane, or sinking */
        int32_t ty;
        if (pa_fl.last_key >= 0) {
            int32_t l = pa_near_lane((uint32_t)pa_fl.last_key);
            int32_t f = pa_clamp((int32_t)dt * 14, 0, 256);
            ty = pa_lane_y(l, FL_TOP, FL_BOT) << 8;
            pa_fl.y += (ty - pa_fl.y) * f / 256;
            pa_fl.vy = 0;
            pa_fl.wing++;
        } else {
            pa_fl.vy += (int32_t)dt * 3;
            pa_fl.y += pa_fl.vy * (int32_t)dt / 16;
        }
        pa_fl.y = pa_clamp(pa_fl.y, FL_TOP << 8, (FL_BOT + 4) << 8);
    }
    for (i = 0; i < pa_fl.ng; i++) {                        /* the gates the bird reaches */
        int32_t x = fl_gate_x(pa_fl.g[i].t8);
        if (pa_fl.g[i].st == 0 && x <= FL_X) {
            int32_t gy = pa_lane_y(pa_fl.g[i].lane, FL_TOP, FL_BOT);
            if (pa_abs((pa_fl.y >> 8) - gy) <= fl_gap() && pa_fl.last_key >= 0) {
                pa_fl.g[i].st = 1;
                pa_fl.combo++;
                pa_fl.score += 1 + pa_fl.combo / 8;
                if (pa_fl.combo == 8) fl_msg("NICE!", 900);
                if (pa_fl.combo == 24) fl_msg("ON FIRE!", 900);
            } else {
                pa_fl.g[i].st = 2;
                pa_fl.combo = 0;
                pa_fl.flash_until = pa_now + 300u;
                pa_drum(PA_TOM, 110);
                if (--pa_fl.lives <= 0) {
                    pa_fl.over = 1;
                    if (pa_fl.score > pa_fl.best) pa_fl.best = pa_fl.score;
                    pa_all_off();
                    return;
                }
            }
        }
    }
    {   /* forget the gates gone off screen; speed up in endless */
        uint32_t k = 0;
        for (i = 0; i < pa_fl.ng; i++)
            if (fl_gate_x(pa_fl.g[i].t8) > -10)
                pa_fl.g[k++] = pa_fl.g[i];
        pa_fl.ng = k;
    }
    if (pa_fl.endless && pa_fl.bar8 != 8u) {
        pa_fl.bar8 = 8;
        fl_msg("ENDLESS!", 1500);
    }
    if (pa_fl.endless && pa_fl.gen_i / 32 > pa_fl.round && pa_fl.clk.bpm < 132u) {
        /* a tempo change keeps the 8th position: restart the clock where it is */
        uint32_t pos = pa_clock_pos(&pa_fl.clk), nb = pa_fl.clk.bpm + 8u;
        pa_fl.round = pa_fl.gen_i / 32;
        pa_fl.clk.t0 = pa_now - (uint32_t)((pos / 32u) * 3750u / nb) - ((pos % 32u) * 3750u / 32u) / nb;
        pa_fl.clk.bpm = nb;
        fl_msg("FASTER!", 1000);
    }
}

static void fl_draw(void)
{
    uint32_t i, l;
    char b[24];
    int32_t by = pa_fl.y >> 8, gap = fl_gap();
    pa_cls(pa_now < pa_fl.flash_until ? C_PLUM : C_NAVY);
    for (i = 0; i < 18u; i++)                            /* fixed stars */
        pa_pset((int32_t)((i * 53u + 7u) % 120u), (int32_t)(FL_TOP + (i * 37u) % 70u), C_DGREY);
    for (l = 0; l < pa_sc.n; l++) {                         /* the lanes, faint; the root's brighter */
        int32_t y = pa_lane_y((int32_t)l, FL_TOP, FL_BOT), x;
        for (x = 2; x < PA_W; x += 4)
            pa_pset(x, y, l == pa_sc.base ? C_LAV : C_DGREY);
    }
    pa_rect(0, FL_BOT + 6, PA_W, 2, C_GREEN);
    for (i = 0; i < pa_fl.ng; i++) {
        int32_t x = fl_gate_x(pa_fl.g[i].t8), gy = pa_lane_y(pa_fl.g[i].lane, FL_TOP, FL_BOT);
        uint32_t c = pa_fl.g[i].st == 1 ? C_LIME : pa_fl.g[i].st == 2 ? C_RED : C_GREEN;
        if (x < -6 || x > PA_W)
            continue;
        pa_rect(x - 2, FL_TOP - 4, 5, gy - gap - (FL_TOP - 4), c);
        pa_rect(x - 2, gy + gap + 1, 5, FL_BOT + 6 - (gy + gap + 1), c);
        pa_rect(x - 3, gy - gap - 2, 7, 2, pa_fl.g[i].st == 1 ? C_YELLOW : C_LIME);
        pa_rect(x - 3, gy + gap + 1, 7, 2, pa_fl.g[i].st == 1 ? C_YELLOW : C_LIME);
        if (pa_fl.g[i].st != 1)
            pa_pset(x, gy, pa_lane_col(pa_fl.g[i].lane));
    }
    {   /* the bird */
        static const uint8_t BIRD_A[8] = {0x3C, 0x7A, 0xFF, 0xFE, 0x7C, 0x38, 0, 0};
        static const uint8_t BIRD_B[8] = {0x3C, 0x7A, 0xFF, 0x7E, 0xFC, 0x18, 0, 0};
        pa_spr(FL_X - 4, by - 3, (pa_fl.wing / 4u) & 1u ? BIRD_B : BIRD_A, C_YELLOW, 1);
        pa_pset(FL_X + 1, by - 2, C_BLACK);
        pa_rect(FL_X + 4, by - 1, 2, 1, C_ORANGE);
    }
    pa_rect(0, 0, PA_W, 9, C_BLACK);                     /* HUD */
    b[0] = 0;
    pa_strcat(b, "SCORE ");
    pa_itoa(b + 6, pa_fl.score);
    pa_text(2, 2, b, C_WHITE, 1);
    pa_text_c(64, 2, pa_fl.endless ? "ENDLESS" : "GRACE", C_LAV, 1);
    for (i = 0; i < (uint32_t)pa_fl.lives; i++)
        pa_heart(112 - (int32_t)i * 7, 2, C_RED);
    if (pa_fl.over) {
        pa_rect(14, 40, 92, 36, C_BLACK);
        pa_frame(14, 40, 92, 36, C_RED);
        pa_text_c(60, 45, "GAME OVER", C_RED, 2);
        b[0] = 0;
        pa_strcat(b, "BEST ");
        pa_itoa(b + 5, pa_fl.best);
        pa_text_c(60, 59, b, C_WHITE, 1);
        pa_text_c(60, 67, "PLAY: AGAIN", C_LGREY, 1);
    } else if (pa_now < pa_fl.msg_until)
        pa_text_c(60, 30, pa_fl.msg, C_YELLOW, 2);
    {   /* the next gate's key, blinking */
        uint32_t t = 0;
        for (i = 0; i < pa_fl.ng; i++)
            if (pa_fl.g[i].st == 0) { t = 1u << pa_sc.key[(uint32_t)pa_fl.g[i].lane]; break; }
        pa_minikb(pa_fl.over ? 0 : t, (pa_now / 200u) & 1u);
    }
}

static uint32_t fl_leds(void)
{
    uint32_t i;
    for (i = 0; i < pa_fl.ng; i++)
        if (pa_fl.g[i].st == 0)
            return 1u << pa_sc.key[(uint32_t)pa_fl.g[i].lane];
    return 0;
}
