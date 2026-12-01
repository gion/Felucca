/* SPDX-License-Identifier: GPL-3.0-only
 * ECHO: the game sings a short phrase; each note puts a platform at its height. Play it back and the little
 * singer hops from platform to platform. Every third round is a GUESS round (the Bobby McFerrin moment): the
 * phrase is a pattern and only its next note is missing. Your ear knows it before you do. */
#define EC_TOP 22
#define EC_BOT 100
#define EC_MAX 8

enum { EP_LISTEN, EP_AUTO, EP_TURN, EP_WIN, EP_MISS, EP_OVER };

static struct {
    int32_t phase, len, round, lives, score, best, i, guess;
    int8_t lane[EC_MAX];
    uint8_t shown[EC_MAX];
    uint32_t t_next, t_phase, bpm;
    int32_t from, to;                    /* the hop: platform indexes, -1 the ground */
    uint32_t hop_t0;
    int32_t miss_i;
    pa_clock_t clk;
} pa_ec;

static int32_t ec_x(int32_t i)
{
    return i < 0 ? 8 : 20 + i * 96 / pa_ec.len + 48 / pa_ec.len - 5;
}
static int32_t ec_y(int32_t i) { return i < 0 ? EC_BOT + 4 : pa_lane_y(pa_ec.lane[i], EC_TOP, EC_BOT); }

static void ec_phrase(void)
{
    int32_t i, n = (int32_t)pa_sc.n;
    pa_ec.guess = pa_ec.round % 3 == 2;
    pa_ec.len = pa_clamp(3 + pa_ec.round / 3, 3, 6) + (pa_ec.guess ? 1 : 0);
    if (pa_ec.guess) {                      /* a pattern; its last note is the answer */
        int32_t type = pa_rnd(4), s, d[EC_MAX], lo = 99, hi = -99;
        static const int8_t ZIG[EC_MAX] = {0, 2, 1, 3, 2, 4, 3, 5};
        static const int8_t ARCH[EC_MAX] = {0, 1, 2, 1, 2, 3, 2, 3};
        for (i = 0; i < pa_ec.len; i++) {
            d[i] = type == 0 ? i : type == 1 ? -i : type == 2 ? ZIG[i] : ARCH[i];
            if (d[i] < lo) lo = d[i];
            if (d[i] > hi) hi = d[i];
        }
        s = pa_clamp((int32_t)pa_sc.base - (lo + hi) / 2 + pa_rnd(3) - 1, -lo, n - 1 - hi);
        for (i = 0; i < pa_ec.len; i++)
            pa_ec.lane[i] = (int8_t)(s + d[i]);
    } else {
        int32_t l = (int32_t)pa_sc.base + pa_rnd(5) - 2;
        for (i = 0; i < pa_ec.len; i++) {
            static const int8_t STEP[8] = {-2, -1, -1, 1, 1, 2, -3, 3};
            pa_ec.lane[i] = (int8_t)pa_clamp(l, 0, n - 1);
            l = pa_clamp(l + STEP[pa_rnd(i ? 8 : 6)], 1, n - 2);
        }
    }
}

static void ec_listen(uint32_t delay)
{
    uint32_t i;
    for (i = 0; i < EC_MAX; i++)
        pa_ec.shown[i] = 0;
    pa_ec.phase = EP_LISTEN;
    pa_ec.i = 0;
    pa_ec.from = pa_ec.to = -1;
    pa_ec.t_next = pa_now + delay;
    pa_ec.t_phase = pa_now;
}

static void ec_start(void)
{
    int32_t keep = pa_ec.best;
    uint8_t *p = (uint8_t *)&pa_ec;
    uint32_t i;
    for (i = 0; i < sizeof pa_ec; i++)
        p[i] = 0;
    pa_ec.best = keep;
    pa_ec.lives = 3;
    pa_ec.bpm = 96;
    pa_clock_start(&pa_ec.clk, 84);
    ec_phrase();
    ec_listen(1200);
}

static void ec_hop(int32_t to)
{
    pa_ec.from = pa_ec.to;
    pa_ec.to = to;
    pa_ec.hop_t0 = pa_now;
}

static void ec_key(uint32_t k, int down)
{
    int32_t l;
    if (!down || pa_ec.phase != EP_TURN)
        return;
    l = pa_lane_of_key(k);
    if (l == pa_ec.lane[pa_ec.i]) {
        pa_ec.shown[pa_ec.i] = 2;
        ec_hop(pa_ec.i);
        pa_ec.i++;
        pa_ec.score++;
        if (pa_ec.i >= pa_ec.len) {
            pa_ec.phase = EP_WIN;
            pa_ec.t_phase = pa_now;
            pa_ec.score += pa_ec.guess ? 5 : pa_ec.len;
            pa_drum(PA_SNARE, 60);
        }
    } else {
        pa_ec.phase = EP_MISS;
        pa_ec.miss_i = pa_ec.i;
        pa_ec.t_phase = pa_now;
        pa_drum(PA_TOM, 100);
        if (--pa_ec.lives <= 0) {
            pa_ec.phase = EP_OVER;
            if (pa_ec.score > pa_ec.best) pa_ec.best = pa_ec.score;
        }
    }
}

static void ec_button(uint32_t b)
{
    if (b == PA_B_OK && pa_ec.phase == EP_OVER)
        ec_start();
    else if (b == PA_B_OK && pa_ec.phase == EP_TURN)   /* hear it again (costs nothing) */
        ec_listen(300);
}

static void ec_tick(uint32_t dt)
{
    uint32_t beat = 60000u / pa_ec.bpm, s;
    (void)dt;
    while (pa_clock_step(&pa_ec.clk, &s))                   /* a soft pulse under everything */
        if (pa_ec.phase != EP_OVER) {
            if ((s & 7u) == 0) pa_note(PA_CH_BASS, 36u + pa_sc.root, 60, 400);
            pa_drum(PA_HAT, (s & 1u) ? 15 : 30);
        }
    switch (pa_ec.phase) {
    case EP_LISTEN:
        if ((int32_t)(pa_now - pa_ec.t_next) >= 0) {
            int32_t last = pa_ec.guess ? pa_ec.len - 1 : pa_ec.len;
            if (pa_ec.i < last) {
                pa_note(PA_CH_LEAD, pa_lane_note(pa_ec.lane[pa_ec.i]), 100, beat * 3u / 4u);
                pa_ec.shown[pa_ec.i] = 1;
                pa_ec.i++;
                pa_ec.t_next = pa_now + beat;
            } else {
                if (pa_ec.guess) pa_ec.shown[pa_ec.len - 1] = 3;     /* the "?" */
                pa_ec.i = 0;
                pa_ec.phase = pa_ec.guess ? EP_AUTO : EP_TURN;
                pa_ec.t_next = pa_now + beat / 2u;
                pa_ec.t_phase = pa_now;
            }
        }
        break;
    case EP_AUTO:                                         /* GUESS: the singer walks the known notes */
        if ((int32_t)(pa_now - pa_ec.t_next) >= 0) {
            if (pa_ec.i < pa_ec.len - 1) {
                pa_note(PA_CH_LEAD, pa_lane_note(pa_ec.lane[pa_ec.i]), 70, beat / 2u);
                pa_ec.shown[pa_ec.i] = 2;
                ec_hop(pa_ec.i);
                pa_ec.i++;
                pa_ec.t_next = pa_now + beat * 2u / 3u;
            } else {
                pa_ec.phase = EP_TURN;
                pa_ec.t_phase = pa_now;
            }
        }
        break;
    case EP_WIN:
        if (pa_now - pa_ec.t_phase > 1300u) {
            pa_ec.round++;
            if (pa_ec.round % 4 == 3 && pa_ec.bpm < 150u) pa_ec.bpm += 8u;
            ec_phrase();
            ec_listen(200);
        }
        break;
    case EP_MISS:
        if (pa_now - pa_ec.t_phase > 1200u)
            ec_listen(200);
        break;
    default:
        break;
    }
}

static void ec_draw(void)
{
    int32_t i, l;
    char b[24];
    uint32_t blink = (pa_now / 200u) & 1u;
    pa_cls(C_BLACK);
    for (l = 0; l < (int32_t)pa_sc.n; l++) {
        int32_t y = pa_lane_y(l, EC_TOP, EC_BOT), x;
        for (x = 1; x < PA_W; x += 6)
            pa_pset(x, y, l == (int32_t)pa_sc.base ? C_PLUM : C_NAVY);
    }
    pa_rect(0, EC_BOT + 7, 18, 3, C_BROWN);               /* the ground */
    for (i = 0; i < pa_ec.len; i++) {
        int32_t x = ec_x(i), y = ec_y(i);
        uint32_t c = pa_lane_col(pa_ec.lane[i]);
        if (!pa_ec.shown[i])
            continue;
        if (pa_ec.phase == EP_MISS && i == pa_ec.miss_i) {
            x += (int32_t)((pa_now / 40u) & 1u) * 2 - 1;
            c = C_RED;
        }
        if (pa_ec.shown[i] == 3) {                          /* GUESS: the answer is yours */
            pa_frame(x, y + 3, 11, 3, blink ? C_YELLOW : C_DGREY);
            pa_text(x + 4, y - 4, "?", C_YELLOW, 1);
            continue;
        }
        pa_rect(x, y + 3, 11, 3, pa_ec.shown[i] == 2 ? c : C_DGREY);
        pa_rect(x, y + 3, 11, 1, c);
        if (pa_ec.shown[i] == 1 && pa_ec.phase == EP_LISTEN && i == pa_ec.i - 1)
            pa_text(x + 4, y - 5, "*", C_WHITE, 1);
    }
    {   /* the singer: a hop is a parabola from the last platform */
        uint32_t t = pa_now - pa_ec.hop_t0, T = 220;
        int32_t x0 = ec_x(pa_ec.from) + 3, y0 = ec_y(pa_ec.from), x1 = ec_x(pa_ec.to) + 3, y1 = ec_y(pa_ec.to), x, y;
        if (pa_ec.phase == EP_LISTEN) { x0 = x1 = ec_x(-1) + 3; y0 = y1 = ec_y(-1); t = T; }
        if (t >= T) { x = x1; y = y1; }
        else {
            x = x0 + (x1 - x0) * (int32_t)t / (int32_t)T;
            y = y0 + (y1 - y0) * (int32_t)t / (int32_t)T - (int32_t)(t * (T - t) * 40u / (T * T));
        }
        pa_rect(x - 1, y - 4, 7, 7, C_PINK);
        pa_rect(x, y - 5, 5, 1, C_PINK);
        pa_pset(x + 1, y - 2, C_BLACK);
        pa_pset(x + 3, y - 2, C_BLACK);
        if (pa_ec.phase == EP_WIN) pa_rect(x + 1, y, 3, 1, C_BLACK);   /* a smile */
    }
    pa_rect(0, 0, PA_W, 9, C_NAVY);
    b[0] = 0;
    pa_strcat(b, "ROUND ");
    pa_itoa(b + 6, pa_ec.round + 1);
    pa_text(2, 2, b, C_WHITE, 1);
    b[0] = 0;
    pa_itoa(b, pa_ec.score);
    pa_text_c(64, 2, b, C_YELLOW, 1);
    for (i = 0; i < pa_ec.lives; i++)
        pa_heart(112 - i * 7, 2, C_RED);
    {
        const char *m = "";
        uint32_t c = C_WHITE;
        if (pa_ec.phase == EP_LISTEN) { m = pa_ec.guess ? "WHAT COMES NEXT?" : "LISTEN..."; c = C_LAV; }
        else if (pa_ec.phase == EP_AUTO) { m = "WHAT COMES NEXT?"; c = C_LAV; }
        else if (pa_ec.phase == EP_TURN) { m = pa_ec.guess ? "SING THE ? NOTE" : "YOUR TURN"; c = C_LIME; }
        else if (pa_ec.phase == EP_WIN) { m = pa_ec.guess ? "YOU KNEW IT!" : "NICE!"; c = C_YELLOW; }
        else if (pa_ec.phase == EP_MISS) { m = "AGAIN, LISTEN"; c = C_RED; }
        pa_text_c(60, 12, m, c, 1);
    }
    if (pa_ec.phase == EP_OVER) {
        pa_rect(14, 40, 92, 36, C_BLACK);
        pa_frame(14, 40, 92, 36, C_RED);
        pa_text_c(60, 45, "GAME OVER", C_RED, 2);
        b[0] = 0;
        pa_strcat(b, "BEST ");
        pa_itoa(b + 5, pa_ec.best);
        pa_text_c(60, 59, b, C_WHITE, 1);
        pa_text_c(60, 67, "PLAY: AGAIN", C_LGREY, 1);
    }
    {   /* the keyboard: the note being sung; after a miss, the one that was wanted */
        uint32_t t = 0;
        if (pa_ec.phase == EP_LISTEN && pa_ec.i > 0)
            t = 1u << pa_sc.key[(uint32_t)pa_ec.lane[pa_ec.i - 1]];
        if (pa_ec.phase == EP_MISS)
            t = 1u << pa_sc.key[(uint32_t)pa_ec.lane[pa_ec.miss_i]];
        pa_minikb(t, pa_ec.phase == EP_MISS ? blink : 1u);
    }
}

static uint32_t ec_leds(void)
{
    if (pa_ec.phase == EP_LISTEN && pa_ec.i > 0)
        return 1u << pa_sc.key[(uint32_t)pa_ec.lane[pa_ec.i - 1]];
    if (pa_ec.phase == EP_MISS)
        return 1u << pa_sc.key[(uint32_t)pa_ec.lane[pa_ec.miss_i]];
    return 0;
}
