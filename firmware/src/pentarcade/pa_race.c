/* SPDX-License-Identifier: GPL-3.0-only
 * RACE: the band plays I - V - vi - IV. The road's three lanes are the chord's root, third and fifth, and they
 * change with every bar. Play a chord tone (any octave) to steer into its lane and get a boost; a note outside
 * the chord makes the car skid. Dodge the cones, pick up the notes. */
#define RC_HOR 40
#define RC_BOT 111
#define RC_CAM 1920                      /* y = HOR + CAM / distance */
#define RC_CARY 98
#define RC_MAXO 12

static struct {
    pa_clock_t clk;
    int32_t pos, speed;                  /* distance units, units/s */
    int32_t lane, car_x;                 /* car_x x256 */
    int32_t lives, score, best, coins;
    uint32_t boost_until, skid_until, hit_until, label_until;
    int32_t chord_i;
    pa_chord_t ch;
    struct { int32_t p; int8_t lane, kind, alive; } ob[RC_MAXO];
    uint32_t over, sub;                  /* sub: position remainder (ms x units) */
} pa_rc;

static int32_t rc_hw(int32_t y) { return 1 + (y - RC_HOR) * 58 / (RC_BOT - RC_HOR); }
static int32_t rc_lane_x(int32_t lane, int32_t y) { return 60 + (lane - 1) * rc_hw(y) * 2 / 3; }

static void rc_chord(int32_t i)
{
    static const uint8_t SEMIS[4] = {0, 7, 9, 5}, MINOR[4] = {0, 0, 1, 0};
    pa_rc.chord_i = i & 3;
    pa_rc.ch = pa_chord(SEMIS[pa_rc.chord_i], MINOR[pa_rc.chord_i]);
    pa_rc.label_until = pa_now + 500u;
}

static void rc_start(void)
{
    int32_t keep = pa_rc.best;
    uint8_t *p = (uint8_t *)&pa_rc;
    uint32_t i;
    for (i = 0; i < sizeof pa_rc; i++)
        p[i] = 0;
    pa_rc.best = keep;
    pa_rc.lives = 3;
    pa_rc.lane = 1;
    pa_rc.car_x = 60 << 8;
    pa_rc.speed = 420;
    rc_chord(0);
    pa_clock_start(&pa_rc.clk, 104);
}

static void rc_key(uint32_t k, int down)
{
    uint32_t pc = pa_pc(k), i;
    if (!down || pa_rc.over)
        return;
    for (i = 0; i < 3u; i++)
        if (pa_rc.ch.pc[i] == pc) {
            pa_rc.lane = (int32_t)i;
            pa_rc.boost_until = pa_now + pa_beat_ms(&pa_rc.clk);
            pa_rc.skid_until = 0;
            return;
        }
    pa_rc.skid_until = pa_now + pa_beat_ms(&pa_rc.clk) / 2u;
}

static void rc_button(uint32_t b)
{
    if (b == PA_B_OK && pa_rc.over)
        rc_start();
}

static void rc_tick(uint32_t dt)
{
    uint32_t s, i;
    int32_t target;
    if (pa_rc.over)
        return;
    while (pa_clock_step(&pa_rc.clk, &s)) {
        if ((s & 7u) == 0u) {                            /* a new bar: a new chord, new lanes */
            rc_chord((int32_t)(s / 8u));
            pa_play_chord(&pa_rc.ch, 70, pa_beat_ms(&pa_rc.clk) * 4u - 40u);
        }
        if ((s & 7u) == 4u)
            pa_note(PA_CH_BASS, 36u + pa_rc.ch.pc[0], 80, pa_beat_ms(&pa_rc.clk));
        pa_groove(s, 80);
        if ((s & 1u) == 0u && s >= 8u) {                 /* something on the road every beat */
            for (i = 0; i < RC_MAXO && pa_rc.ob[i].alive; i++)
                ;
            if (i < RC_MAXO) {
                pa_rc.ob[i].alive = 1;
                pa_rc.ob[i].lane = (int8_t)pa_rnd(3);
                pa_rc.ob[i].kind = (int8_t)(pa_rnd(10) < 3 ? 1 : 0);   /* 1: a note to pick up */
                pa_rc.ob[i].p = pa_rc.pos + RC_CAM;
            }
        }
    }
    target = pa_rc.speed;
    if (pa_now < pa_rc.boost_until) target = pa_rc.speed * 3 / 2;
    if (pa_now < pa_rc.skid_until || pa_now < pa_rc.hit_until) target = pa_rc.speed / 2;
    pa_rc.sub += (uint32_t)target * dt;
    pa_rc.pos += (int32_t)(pa_rc.sub / 1000u);
    pa_rc.sub %= 1000u;
    pa_rc.speed = pa_clamp(420 + pa_rc.pos / 400, 420, 760);  /* faster the farther you get */
    {
        int32_t tx = rc_lane_x(pa_rc.lane, RC_CARY) << 8, f = pa_clamp((int32_t)dt * 12, 0, 256);
        pa_rc.car_x += (tx - pa_rc.car_x) * f / 256;
    }
    for (i = 0; i < RC_MAXO; i++) {
        int32_t d = pa_rc.ob[i].p - pa_rc.pos;
        int32_t car_lane = pa_rc.car_x < (rc_lane_x(0, RC_CARY) + rc_lane_x(1, RC_CARY)) << 7 ? 0 :
                           pa_rc.car_x > (rc_lane_x(1, RC_CARY) + rc_lane_x(2, RC_CARY)) << 7 ? 2 : 1;
        if (!pa_rc.ob[i].alive)
            continue;
        if (d < 8) { pa_rc.ob[i].alive = 0; continue; }
        if (d < 42 && d > 22 && pa_rc.ob[i].lane == car_lane) {
            pa_rc.ob[i].alive = 0;
            if (pa_rc.ob[i].kind) {
                pa_rc.coins++;
                pa_note(PA_CH_LEAD, 72u + pa_rc.ch.pc[(uint32_t)car_lane], 90, 180);
            } else {
                pa_rc.hit_until = pa_now + 700u;
                pa_drum(PA_TOM, 120);
                if (--pa_rc.lives <= 0) {
                    pa_rc.over = 1;
                    pa_all_off();
                }
            }
        }
    }
    pa_rc.score = pa_rc.pos / 200 + pa_rc.coins * 5;
    if (pa_rc.over && pa_rc.score > pa_rc.best)
        pa_rc.best = pa_rc.score;
}

static void rc_draw(void)
{
    int32_t y, i;
    char b[24];
    static const uint8_t SKY[5] = {C_NAVY, C_NAVY, C_PLUM, C_PLUM, C_PINK};
    for (y = 0; y < RC_HOR; y++)
        pa_rect(0, y, PA_W, 1, y >= RC_HOR - 4 ? C_ORANGE : SKY[y * 5 / RC_HOR]);
    pa_disc(92, RC_HOR - 4, 9, C_YELLOW);
    for (i = 0; i < PA_W; i++) {                         /* hills */
        int32_t h = 4 + ((i * 7) % 11) / 3 + (i % 23 < 12 ? i % 23 : 23 - i % 23) / 3;
        pa_rect(i, RC_HOR - h, 1, h, C_NAVY);
    }
    for (y = RC_HOR; y <= RC_BOT; y++) {                  /* the road, row by row */
        int32_t z = RC_CAM / (y - RC_HOR + 1), hw = rc_hw(y), r = ((z + pa_rc.pos) / 70) & 1, dash = ((z + pa_rc.pos) / 110) & 1;
        int32_t rw = hw / 9 + 1;
        pa_rect(0, y, PA_W, 1, C_GREEN);
        pa_rect(60 - hw, y, hw * 2, 1, C_DGREY);
        pa_rect(60 - hw - rw, y, rw, 1, r ? C_RED : C_WHITE);
        pa_rect(60 + hw, y, rw, 1, r ? C_RED : C_WHITE);
        if (dash) {
            pa_rect(60 - hw / 3, y, hw / 30 + 1, 1, C_LGREY);
            pa_rect(60 + hw / 3, y, hw / 30 + 1, 1, C_LGREY);
        }
    }
    for (i = 0; i < RC_MAXO; i++) {                      /* far ones first is not needed: few and apart */
        int32_t d = pa_rc.ob[i].p - pa_rc.pos, oy, ox, w, r;
        if (!pa_rc.ob[i].alive || d <= 0)
            continue;
        oy = RC_HOR + RC_CAM / d;
        if (oy > RC_BOT) continue;
        ox = rc_lane_x(pa_rc.ob[i].lane, oy);
        w = rc_hw(oy) / 4 + 1;
        if (pa_rc.ob[i].kind) {
            pa_disc(ox, oy - w / 2, w / 2, C_YELLOW);
            if (w > 8) pa_text(ox - 1, oy - w / 2 - 2, "*", C_BROWN, 1);
        } else
            for (r = 0; r < w; r++) {
                int32_t rwid = r + 1;
                pa_rect(ox - rwid / 2, oy - w + r, rwid, 1, (r * 3 / w) == 1 ? C_WHITE : C_ORANGE);
            }
    }
    {   /* the car */
        int32_t x = (pa_rc.car_x >> 8) - 8, cy = RC_CARY - 6;
        if (pa_now < pa_rc.skid_until) x += (int32_t)((pa_now / 50u) & 1u) * 2 - 1;
        if (!(pa_now < pa_rc.hit_until && ((pa_now / 80u) & 1u))) {
            if (pa_now < pa_rc.boost_until)
                pa_rect(x + 4, cy + 7, 8, 2 + (int32_t)((pa_now / 60u) & 1u), (pa_now / 60u) & 1u ? C_YELLOW : C_ORANGE);
            pa_rect(x + 3, cy, 10, 3, C_RED);
            pa_rect(x + 4, cy + 1, 8, 1, C_BLUE);
            pa_rect(x, cy + 3, 16, 4, C_RED);
            pa_rect(x + 1, cy + 4, 2, 1, C_YELLOW);
            pa_rect(x + 13, cy + 4, 2, 1, C_YELLOW);
            pa_rect(x, cy + 7, 3, 2, C_BLACK);
            pa_rect(x + 13, cy + 7, 3, 2, C_BLACK);
        }
    }
    for (i = 0; i < 3; i++) {                            /* the lanes' notes */
        const char *n = PA_NOTE[pa_rc.ch.pc[i]];
        int32_t x = rc_lane_x(i, 106);
        uint32_t c = i == 0 ? C_YELLOW : i == 1 ? C_LIME : C_BLUE;
        pa_rect(x - 5, 104, 11, 7, C_BLACK);
        pa_text_c(x, 105, n, pa_now < pa_rc.label_until && ((pa_now / 100u) & 1u) ? C_WHITE : c, 1);
    }
    pa_rect(0, 0, PA_W, 9, C_BLACK);
    b[0] = 0;
    pa_strcat(b, "SCORE ");
    pa_itoa(b + 6, pa_rc.score);
    pa_text(2, 2, b, C_WHITE, 1);
    for (i = 0; i < pa_rc.lives; i++)
        pa_heart(112 - i * 7, 2, C_RED);
    pa_text_sh(60 - pa_text_w(pa_rc.ch.name, 2) / 2, 13, pa_rc.ch.name, C_WHITE, 2);
    if (pa_rc.over) {
        pa_rect(14, 40, 92, 36, C_BLACK);
        pa_frame(14, 40, 92, 36, C_RED);
        pa_text_c(60, 45, "CRASHED", C_RED, 2);
        b[0] = 0;
        pa_strcat(b, "BEST ");
        pa_itoa(b + 5, pa_rc.best);
        pa_text_c(60, 59, b, C_WHITE, 1);
        pa_text_c(60, 67, "PLAY: AGAIN", C_LGREY, 1);
    }
    {
        uint32_t t = 0, k;
        for (k = 0; k < PA_KEYS; k++)
            if (pa_pc(k) == pa_rc.ch.pc[0] || pa_pc(k) == pa_rc.ch.pc[1] || pa_pc(k) == pa_rc.ch.pc[2])
                t |= 1u << k;
        pa_minikb(pa_rc.over ? 0 : t, 1);
    }
}

static uint32_t rc_leds(void)
{
    uint32_t t = 0, k;
    for (k = 0; k < PA_KEYS; k++)
        if (pa_pc(k) == pa_rc.ch.pc[0] || pa_pc(k) == pa_rc.ch.pc[1] || pa_pc(k) == pa_rc.ch.pc[2])
            t |= 1u << k;
    return t;
}
