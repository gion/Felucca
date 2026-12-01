/* SPDX-License-Identifier: GPL-3.0-only
 * PENTARCADE: the menu and the dispatch to the four games. One file to include (a unity build, as Felucca's).
 * Every name here starts with pa_ or a game's two letters, so it can sit inside Felucca's translation unit. */
#include "pentarcade.h"
#include "pa_gfx.c"
#include "pa_music.c"
#include "pa_flap.c"
#include "pa_echo.c"
#include "pa_race.c"
#include "pa_jam.c"

enum { PG_MENU = -1, PG_FLAP, PG_ECHO, PG_RACE, PG_JAM, PG_COUNT };
static const char *const PA_GNAME[PG_COUNT] = {"FLAP", "ECHO", "RACE", "JAM"};
static const char *const PA_GDESC[PG_COUNT] = {"FLY THROUGH THE MELODY", "SING BACK, GUESS NEXT",
                                              "STEER WITH CHORD TONES", "NO WRONG NOTES"};
static const uint8_t PA_ICON[PG_COUNT][8] = {
    {0x00, 0x3C, 0x7A, 0xFF, 0xFE, 0x7C, 0x38, 0x00},   /* bird */
    {0x00, 0x00, 0x00, 0x03, 0x00, 0x18, 0x00, 0xC0},   /* steps */
    {0x00, 0x00, 0x3C, 0x24, 0xFF, 0xFF, 0x66, 0x00},   /* car */
    {0x10, 0x54, 0x38, 0xFE, 0x38, 0x54, 0x10, 0x00}};  /* spark */

static struct {
    int32_t game, sel, running, full;
    uint32_t last;
    uint8_t btn_down[PA_NB];
} pa_st;

void pa_init(uint32_t seed, uint32_t now_ms)
{
    uint8_t *p = (uint8_t *)&pa_st;
    uint32_t i;
    for (i = 0; i < sizeof pa_st; i++)
        p[i] = 0;
    pa_rng = seed | 1u;
    pa_now = now_ms;
    pa_st.last = now_ms;
    pa_st.game = PG_MENU;
    pa_st.running = 1;
    pa_st.full = 1;
    pa_keys_down = 0;
    pa_scale_set(SC_BLACK);
}

static void pa_enter(int32_t g)
{
    pa_all_off();
    pa_st.game = g;
    pa_st.full = 1;
    if (g == PG_FLAP) fl_start();
    if (g == PG_ECHO) ec_start();
    if (g == PG_RACE) rc_start();
    if (g == PG_JAM) jm_start();
}

void pa_key(uint32_t k, int down)
{
    if (k >= PA_KEYS)
        return;
    if (down) pa_keys_down |= 1u << k;
    else pa_keys_down &= ~(1u << k);
    switch (pa_st.game) {
    case PG_FLAP: fl_key(k, down); break;
    case PG_ECHO: ec_key(k, down); break;
    case PG_RACE: rc_key(k, down); break;
    case PG_JAM: jm_key(k, down); break;
    default: break;
    }
}

static void pa_menu_scale(int32_t d)
{
    pa_scale_set((uint32_t)(((int32_t)pa_sc.id + d + SC_COUNT) % SC_COUNT));
}

void pa_button(uint32_t b, int down)
{
    if (b >= PA_NB)
        return;
    pa_st.btn_down[b] = (uint8_t)down;
    if (!down)
        return;
    if (pa_st.game == PG_MENU) {
        if (b == PA_B_LEFT) pa_st.sel = (pa_st.sel + PG_COUNT - 1) % PG_COUNT;
        if (b == PA_B_RIGHT) pa_st.sel = (pa_st.sel + 1) % PG_COUNT;
        if (b == PA_B_ALT) pa_menu_scale(1);
        if (b == PA_B_OK) pa_enter(pa_st.sel);
        if (b == PA_B_BACK) { pa_all_off(); pa_st.running = 0; }
        return;
    }
    if (b == PA_B_BACK) {
        pa_all_off();
        pa_st.game = PG_MENU;
        pa_st.full = 1;
        return;
    }
    switch (pa_st.game) {
    case PG_FLAP: fl_button(b); break;
    case PG_ECHO: ec_button(b); break;
    case PG_RACE: rc_button(b); break;
    default: break;
    }
}

void pa_enc(uint32_t e, int32_t steps)
{
    if (pa_st.game != PG_MENU || !steps)
        return;
    if (e == 0)
        pa_st.sel = (int32_t)(((pa_st.sel + steps) % PG_COUNT + PG_COUNT) % PG_COUNT);
    else
        pa_menu_scale(steps > 0 ? 1 : -1);
}

int pa_tick(uint32_t now_ms)
{
    uint32_t dt = now_ms - pa_st.last;
    if (dt > 100u) dt = 100u;            /* (a stall: no huge jumps) */
    pa_st.last = now_ms;
    pa_now = now_ms;
    switch (pa_st.game) {
    case PG_FLAP: fl_tick(dt); break;
    case PG_ECHO: ec_tick(dt); break;
    case PG_RACE: rc_tick(dt); break;
    case PG_JAM: jm_tick(dt); break;
    default: break;
    }
    pa_notes_tick();
    return pa_st.running;
}

static void pa_menu_draw(void)
{
    static const char T[] = "PENTARCADE";
    static const uint8_t TC[5] = {C_RED, C_ORANGE, C_YELLOW, C_LIME, C_BLUE};
    int32_t i, x;
    char b[24];
    pa_cls(C_NAVY);
    x = 60 - pa_text_w(T, 2) / 2;
    for (i = 0; T[i]; i++) {             /* the title, a wave through it */
        char one[2];
        int32_t dy = ((int32_t)((pa_now / 90u + (uint32_t)i) % 8u) < 4) ? 0 : -1;
        one[0] = T[i];
        one[1] = 0;
        pa_text(x + i * 8 + 1, 5 + dy + 1, one, C_BLACK, 2);
        pa_text(x + i * 8, 5 + dy, one, TC[(uint32_t)(i + (int32_t)(pa_now / 400u)) % 5u], 2);
    }
    pa_text_c(60, 18, "GAMES FOR YOUR EARS", C_LAV, 1);
    for (i = 0; i < PG_COUNT; i++) {
        int32_t y = 28 + i * 16, on = i == pa_st.sel;
        pa_rect(6, y, 108, 14, on ? C_BLACK : C_NAVY);
        if (on) pa_frame(6, y, 108, 14, (pa_now / 250u) & 1u ? C_YELLOW : C_ORANGE);
        pa_spr(9, y + 3, PA_ICON[i], on ? C_YELLOW : C_LGREY, 1);
        pa_text(20, y + 2, PA_GNAME[i], on ? C_WHITE : C_LGREY, 1);
        pa_text(20, y + 8, PA_GDESC[i], on ? C_LAV : C_DGREY, 1);
    }
    b[0] = 0;
    pa_strcat(b, "< ");
    pa_strcat(b, SC_NAME[pa_sc.id]);
    pa_strcat(b, " >");
    pa_text_c(60, 94, "SCALE  (SCL / ALGO)", C_DGREY, 1);
    pa_text_c(60, 101, b, C_PEACH, 1);
    pa_minikb(0, 0);
}

uint32_t pa_render(int full)
{
    switch (pa_st.game) {
    case PG_FLAP: fl_draw(); break;
    case PG_ECHO: ec_draw(); break;
    case PG_RACE: rc_draw(); break;
    case PG_JAM: jm_draw(); break;
    default: pa_menu_draw(); break;
    }
    full |= pa_st.full;
    pa_st.full = 0;
    return pa_present(full);
}

uint32_t pa_leds(void)
{
    switch (pa_st.game) {
    case PG_FLAP: return fl_leds();
    case PG_ECHO: return ec_leds();
    case PG_RACE: return rc_leds();
    case PG_JAM: return jm_leds();
    default: return 0;
    }
}
