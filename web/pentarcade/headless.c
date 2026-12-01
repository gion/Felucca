/* SPDX-License-Identifier: GPL-3.0-only */
/* PENTARCADE headless test: drives the core like the FM-1 does, dumps screens (PPM) and stats.
 *   cc -O1 -fsanitize=address,undefined headless.c -o headless && ./headless outdir */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../firmware/src/pentarcade/pentarcade.c"

static uint16_t fb[240 * 240];
static uint32_t notes_on, notes_off, max_bytes, frames, sum_bytes;

void pa_host_note(uint32_t ch, uint32_t note, uint32_t vel)
{
    if (ch >= PA_NCH || note > 127u || vel > 127u) { printf("BAD NOTE %u %u %u\n", ch, note, vel); exit(1); }
    if (vel) notes_on++; else notes_off++;
}
void pa_host_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    uint32_t i, j;
    if (x + w > 240u || y + h > 240u) { printf("BAD BLIT %u %u %u %u\n", x, y, w, h); exit(1); }
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            fb[(y + j) * 240u + x + i] = px[j * w + i];
}

static const char *outdir;
static void shot(const char *name)
{
    char p[256];
    FILE *f;
    uint32_t i;
    snprintf(p, sizeof p, "%s/%s.ppm", outdir, name);
    f = fopen(p, "wb");
    fprintf(f, "P6 240 240 255\n");
    for (i = 0; i < 240u * 240u; i++) {
        uint16_t c = fb[i];
        fputc(((c >> 11) & 31) * 255 / 31, f);
        fputc(((c >> 5) & 63) * 255 / 63, f);
        fputc((c & 31) * 255 / 31, f);
    }
    fclose(f);
}

static uint32_t now = 1000;
static void run(uint32_t ms)
{
    uint32_t t;
    for (t = 0; t < ms; t += 16) {
        uint32_t b;
        now += 16;
        pa_tick(now);
        b = pa_render(0);
        frames++;
        sum_bytes += b;
        if (b > max_bytes) max_bytes = b;
    }
}
static void tap(uint32_t k, uint32_t hold) { pa_key(k, 1); run(hold); pa_key(k, 0); }
static void btn(uint32_t b) { pa_button(b, 1); run(16); pa_button(b, 0); run(16); }

static void stats(const char *what)
{
    printf("%-14s frames %5u  avg %6u B/frame (%5.1f ms SPI)  max %6u B (%5.1f ms)  notes on %u off %u\n", what, frames,
           frames ? sum_bytes / frames : 0, frames ? sum_bytes / frames * 8.0 / 12000.0 : 0, max_bytes,
           max_bytes * 8.0 / 12000.0, notes_on, notes_off);
    frames = sum_bytes = max_bytes = 0;
}

/* autopilot for FLAP: hold the key of the next gate */
static void flap_auto(uint32_t ms, int perfect)
{
    uint32_t t, cur = 99;
    for (t = 0; t < ms; t += 16) {
        uint32_t i, want = 99;
        for (i = 0; i < pa_fl.ng; i++)
            if (pa_fl.g[i].st == 0) { want = pa_sc.key[(uint32_t)pa_fl.g[i].lane]; break; }
        if (!perfect && (t / 3000u) % 2u) want = 99;
        if (want != cur) {
            if (cur != 99) pa_key(cur, 0);
            if (want != 99) pa_key(want, 1);
            cur = want;
        }
        run(16);
    }
    if (cur != 99) pa_key(cur, 0);
}

int main(int argc, char **argv)
{
    uint32_t i, s;
    outdir = argc > 1 ? argv[1] : ".";
    pa_init(42, now);
    pa_render(1);
    run(500);
    shot("00_menu");
    stats("menu");
    for (s = 0; s < 3u; s++) {               /* every scale, every game */
        for (i = 0; i < 4u; i++) {
            char n[64];
            pa_st.sel = (int32_t)i;
            btn(PA_B_OK);
            if (i == 0) {
                run(1500); snprintf(n, sizeof n, "1%u_flap_ready", s); if (s == 0) shot(n);
                flap_auto(25000, 1);
                snprintf(n, sizeof n, "1%u_flap_play", s); shot(n);
                printf("flap scale %u: score %d lives %d endless %d bpm %u\n", s, pa_fl.score, pa_fl.lives, pa_fl.endless, pa_fl.clk.bpm);
                flap_auto(60000, 1);
                printf("flap later: score %d lives %d endless %d bpm %u\n", pa_fl.score, pa_fl.lives, pa_fl.endless, pa_fl.clk.bpm);
                flap_auto(30000, 0);
                snprintf(n, sizeof n, "1%u_flap_over", s); if (s == 0) shot(n);
                printf("flap sloppy: lives %d over %u\n", pa_fl.lives, pa_fl.over);
            } else if (i == 1) {
                uint32_t r;
                for (r = 0; r < 8u; r++) {    /* wait for the turn, answer right (once wrong) */
                    uint32_t guard = 0;
                    while (pa_ec.phase != EP_TURN && guard++ < 1000u) run(16);
                    if (r == 0 && s == 0) shot("20_echo_turn");
                    if (r == 3) { tap((pa_sc.key[(uint32_t)pa_ec.lane[pa_ec.i]] + 1u) % 27u, 100); run(200); if (s == 0) shot("21_echo_miss"); continue; }
                    while (pa_ec.phase == EP_TURN) tap(pa_sc.key[(uint32_t)pa_ec.lane[pa_ec.i]], 120), run(80);
                    if (pa_ec.guess && s == 0) shot("22_echo_guess_won");
                    printf("echo scale %u round %d len %d guess %d phase %d score %d lives %d\n", s, pa_ec.round, pa_ec.len, pa_ec.guess, pa_ec.phase, pa_ec.score, pa_ec.lives);
                }
            } else if (i == 2) {
                uint32_t t;
                for (t = 0; t < 30000u; t += 250u) {   /* steer to a lane without a cone */
                    uint32_t j, k, bad[3] = {0, 0, 0}, ln;
                    for (j = 0; j < RC_MAXO; j++)
                        if (pa_rc.ob[j].alive && !pa_rc.ob[j].kind && pa_rc.ob[j].p - pa_rc.pos < 400) bad[(uint32_t)pa_rc.ob[j].lane] = 1;
                    for (ln = 0; ln < 3u && bad[ln]; ln++) ;
                    if (ln == 3u) ln = 1;
                    for (k = 0; k < 27u && pa_pc(k) != pa_rc.ch.pc[ln]; k++) ;
                    tap(k, 100);
                    run(150);
                }
                if (s == 0) shot("30_race");
                printf("race scale %u: score %d coins %d lives %d pos %d speed %d\n", s, pa_rc.score, pa_rc.coins, pa_rc.lives, pa_rc.pos, pa_rc.speed);
                for (i = 0; i < 4000u && !pa_rc.over; i++) run(16);   /* hands off: it should crash */
                printf("race hands off: over %u\n", pa_rc.over);
                if (s == 0) shot("31_race_over");
                i = 2;
            } else {
                uint32_t k;
                for (k = 0; k < 27u; k++) { pa_key(k, 1); run(60); if (k == 13) { if (s == 0) shot("40_jam"); } pa_key(k, 0); run(60); }
                for (k = 0; k < 200u; k++) { pa_key(k % 27u, 1); pa_key((k * 7u) % 27u, 1); run(16); pa_key(k % 27u, 0); pa_key((k * 7u) % 27u, 0); }
                if (s == 0) shot("41_jam_busy");
            }
            snprintf(n, sizeof n, "game %u sc %u", i, s);
            stats(n);
            btn(PA_B_BACK);
            if (pa_noff) printf("pending releases after BACK: %u\n", pa_noff);
        }
        btn(PA_B_ALT);
        run(100);
        if (s == 0) shot("01_menu_cpenta");
    }
    printf("notes on %u off %u (game holds none now: %s)\n", notes_on, notes_off, notes_on == notes_off ? "yes" : "NO");
    btn(PA_B_BACK);
    printf("running after BACK in menu: %d\n", pa_tick(now));
    return 0;
}
