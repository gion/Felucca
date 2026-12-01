/* SPDX-License-Identifier: GPL-3.0-only
 * JAM: no score, no wrong notes. The band loops I - IV; every key in the scale sounds good over it (with
 * BLACK KEYS: every black key). What you play scrolls by as a piano roll, each note a small firework. */
#define JM_TOP 14
#define JM_BOT 104
#define JM_NOTES 24
#define JM_PARTS 48

static struct {
    pa_clock_t clk;
    pa_chord_t ch;
    struct { int32_t x0, x1; int8_t k, held, in; } n[JM_NOTES];   /* x x256, scrolled left */
    struct { int32_t x, y, vx, vy; uint8_t c, life; } p[JM_PARTS];
    uint32_t np, last;
    int32_t played;
} pa_jm;

static int32_t jm_y(uint32_t k) { return JM_BOT - (int32_t)k * (JM_BOT - JM_TOP) / 26; }

static void jm_start(void)
{
    uint8_t *p = (uint8_t *)&pa_jm;
    uint32_t i;
    for (i = 0; i < sizeof pa_jm; i++)
        p[i] = 0;
    pa_jm.ch = pa_chord(0, 0);
    pa_clock_start(&pa_jm.clk, 92);
    pa_jm.last = pa_now;
}

static void jm_burst(int32_t x, int32_t y, uint32_t c, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        uint32_t j = pa_jm.np++ % JM_PARTS;
        int32_t a = pa_rnd(64) - 32, b = pa_rnd(64) - 40;
        pa_jm.p[j].x = x << 8;
        pa_jm.p[j].y = y << 8;
        pa_jm.p[j].vx = a * 20;
        pa_jm.p[j].vy = b * 20;
        pa_jm.p[j].c = (uint8_t)c;
        pa_jm.p[j].life = (uint8_t)(40 + pa_rnd(20));
    }
}

static void jm_key(uint32_t k, int down)
{
    uint32_t i;
    if (down) {
        int in = pa_in_scale(k);
        for (i = 0; i < JM_NOTES && pa_jm.n[i].k; i++)
            ;
        if (i == JM_NOTES) {                             /* full: the leftmost goes */
            uint32_t m = 0;
            for (i = 1; i < JM_NOTES; i++)
                if (pa_jm.n[i].x1 < pa_jm.n[m].x1) m = i;
            i = m;
        }
        pa_jm.n[i].k = (int8_t)(k + 1u);
        pa_jm.n[i].x0 = pa_jm.n[i].x1 = 100 << 8;
        pa_jm.n[i].held = 1;
        pa_jm.n[i].in = (int8_t)in;
        jm_burst(100, jm_y(k), in ? pa_lane_col(pa_lane_of_key(k)) : C_DGREY, in ? 10u : 3u);
        pa_jm.played++;
    } else
        for (i = 0; i < JM_NOTES; i++)
            if (pa_jm.n[i].k == (int8_t)(k + 1u) && pa_jm.n[i].held)
                pa_jm.n[i].held = 0;
}

static void jm_tick(uint32_t dt)
{
    uint32_t s, i;
    int32_t dx = (int32_t)dt * 22 * 256 / 1000;
    while (pa_clock_step(&pa_jm.clk, &s)) {
        if ((s & 15u) == 0u) {                           /* two bars each: I, then IV */
            pa_jm.ch = pa_chord((s / 16u) % 2u ? 5u : 0u, 0);
            pa_play_chord(&pa_jm.ch, 55, pa_beat_ms(&pa_jm.clk) * 8u - 60u);
        }
        if ((s & 7u) == 3u || (s & 7u) == 6u)
            pa_note(PA_CH_BASS, 36u + pa_jm.ch.pc[(s & 7u) == 6u ? 2u : 0u], 70, pa_beat_ms(&pa_jm.clk) / 2u);
        pa_groove(s, 70);
    }
    for (i = 0; i < JM_NOTES; i++) {
        if (!pa_jm.n[i].k) continue;
        pa_jm.n[i].x0 -= dx;
        if (!pa_jm.n[i].held) pa_jm.n[i].x1 -= dx;
        if (pa_jm.n[i].x1 < -(4 << 8)) pa_jm.n[i].k = 0;
    }
    for (i = 0; i < JM_PARTS; i++)
        if (pa_jm.p[i].life) {
            pa_jm.p[i].x += pa_jm.p[i].vx * (int32_t)dt / 64;
            pa_jm.p[i].y += pa_jm.p[i].vy * (int32_t)dt / 64;
            pa_jm.p[i].vy += (int32_t)dt * 8;
            pa_jm.p[i].life--;
        }
}

static void jm_draw(void)
{
    uint32_t i, k;
    pa_cls(C_BLACK);
    for (k = 0; k < PA_KEYS; k++)                        /* the roll's rows: scale keys a shade lighter */
        if (pa_in_scale(k)) {
            int32_t y = jm_y(k), x;
            for (x = 0; x < PA_W; x += 3)
                pa_pset(x, y, pa_pc(k) == pa_jm.ch.pc[0] ? C_PLUM : C_NAVY);
        }
    pa_rect(101, JM_TOP - 2, 1, JM_BOT - JM_TOP + 4, C_DGREY);   /* "now" */
    for (i = 0; i < JM_NOTES; i++) {
        int32_t x0, x1, y;
        uint32_t c;
        if (!pa_jm.n[i].k) continue;
        x0 = pa_jm.n[i].x0 >> 8;
        x1 = pa_jm.n[i].x1 >> 8;
        y = jm_y((uint32_t)(pa_jm.n[i].k - 1));
        c = pa_jm.n[i].in ? pa_lane_col(pa_lane_of_key((uint32_t)(pa_jm.n[i].k - 1))) : C_DGREY;
        pa_rect(x0, y - 1, x1 - x0 + 3, 3, c);
        if (pa_jm.n[i].held) pa_rect(x1, y - 2, 3, 5, C_WHITE);
    }
    for (i = 0; i < JM_PARTS; i++)
        if (pa_jm.p[i].life)
            pa_pset(pa_jm.p[i].x >> 8, pa_jm.p[i].y >> 8, pa_jm.p[i].life > 6u ? pa_jm.p[i].c : C_DGREY);
    pa_rect(0, 0, PA_W, 9, C_NAVY);
    pa_text(2, 2, "JAM", C_WHITE, 1);
    pa_text_c(60, 2, pa_jm.ch.name, C_YELLOW, 1);
    pa_text(118 - pa_text_w(SC_NAME[pa_sc.id], 1), 2, SC_NAME[pa_sc.id], C_LAV, 1);
    if (pa_jm.played < 6)
        pa_text_c(60, 50, pa_sc.id == SC_BLACK ? "ANY BLACK KEY" : "ANY BRIGHT KEY", C_LGREY, 1),
        pa_text_c(60, 58, "SOUNDS GOOD", C_LGREY, 1);
    pa_minikb(0, 0);
}

static uint32_t jm_leds(void)
{
    uint32_t t = 0, k;
    for (k = 0; k < PA_KEYS; k++)
        if (pa_in_scale(k))
            t |= 1u << k;
    return t;
}
