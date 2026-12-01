/* SPDX-License-Identifier: GPL-3.0-only
 * PENTARCADE inside Felucca: the glue between the portable game core (pentarcade/) and the FM-1.
 * Included at the top of main.c (so the firmware and Felucca's browser demo, web/emu, both get it); main.c's
 * loop calls games_poll() each frame.
 *
 *   Enter: hold HOME while powering on, until the PENTARCADE title shows.
 *   Leave: HOME in PENTARCADE's menu (back to Felucca, the project as it was).
 *
 * While a game runs Felucca's UI is paused, but its sound is not: the keys play the selected track as always
 * (set to track 3 on entry, Felucca's LEAD), and the game's band plays tracks 2 (PAD), 4 (DRUM) and 1 (BASS)
 * through the MIDI IN queue, so they sound like whatever presets are loaded there. */
#ifndef FELUCCA_GAMES
#define FELUCCA_GAMES 1
#endif
#if FELUCCA_GAMES
#define PA_SWAP565 1                                    /* the panel's DMA takes RGB565 high byte first */
#define PA_BIG __attribute__((section(".pool")))         /* ~31 KB of frame and strips: in the pool, as the canvases */
#include "pentarcade/pentarcade.c"

static uint8_t pg_on, pg_boot_done, pg_wait_release, pg_sel_save;
static int8_t pg_oct_save;
static uint32_t pg_notes_prev, pg_leds_prev;
static const uint8_t PG_TRK[PA_NCH] = {2, 1, 3, 0};     /* LEAD PAD DRUM BASS -> tracks 3 2 4 1 */

void pa_host_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    lcd_blit(x, y, w, h, px);                           /* (the core alternates two strips: a running DMA's
                                                         * buffer is never the one being drawn) */
}

void pa_host_note(uint32_t ch, uint32_t note, uint32_t vel)
{
    uint32_t c, pkt;
    int32_t t = PG_TRK[ch % PA_NCH];
    for (c = 0; c < 16u && midi_slot(c) != t; c++)       /* the MIDI IN channel that plays track t */
        ;
    if (c == 16u)
        c = 0;                                          /* (MIDI IN SEL: all of it goes to the selected track) */
    pkt = vel ? (0x09u | (0x90u | c) << 8 | (note & 127u) << 16 | (vel & 127u) << 24)
              : (0x08u | (0x80u | c) << 8 | (note & 127u) << 16);
    fm1_irq_off();                                      /* (the USB and TRS ISRs push to the same ring) */
    midi_enqueue(pkt, 2u);
    fm1_irq_on();
}

static void pg_led_key(uint32_t id, int on)          /* as fm1_input.h fm1_led_key (also in web/emu's FM-1) */
{
    uint32_t p, r;
    for (p = 0; p < FM1_NCOL; p++)
        for (r = 1; r < 5u; r++)
            if (FM1_KEYMAP[r][p] == (int8_t)id) {
                if (on)
                    fm1_led[p] |= (uint8_t)(1u << r);
                else
                    fm1_led[p] &= (uint8_t)~(1u << r);
            }
}

static void pg_leds(uint32_t bits)
{
    uint32_t k;
    for (k = 0; k < PA_KEYS; k++)
        if (((bits ^ pg_leds_prev) >> k) & 1u)
            pg_led_key(14u + k, (int)((bits >> k) & 1u));
    pg_leds_prev = bits;
}

static void pg_enter(void)
{
    uint32_t k;
    scr_wake_now();
    fm1_led_anim_stop();
    for (k = 0; k < 14u + PA_KEYS; k++)
        pg_led_key(k, 0);
    pg_leds_prev = 0;
    if (song.playing)
        transport_req = 2;                              /* the sequencer stops: the game is the band now */
    panic_req = (uint8_t)((1u << NTRK) - 1u);
    pg_sel_save = song.sel;
    pg_oct_save = song.octave;
    song.sel = 2;                                       /* the keys play track 3 (LEAD), at the keyboard's octave */
    song.octave = 0;
    fm1_input_edges(0);
    fm1_input_note_edges();
    for (k = 0; k < NE; k++)
        fm1_enc_take(panel.enc[k]);
    pg_notes_prev = 0;
    pg_wait_release = 1;
    pg_on = 1;
    pa_init(fm1_ticks(), fm1_ms);
    pa_render(1);
}

static void pg_exit(void)
{
    uint32_t k;
    pa_all_off();
    pg_leds(0);
    for (k = 0; k < 14u + PA_KEYS; k++)
        pg_led_key(k, 0);
    song.sel = pg_sel_save;
    song.octave = pg_oct_save;
    fm1_input_edges(0);
    for (k = 0; k < NE; k++)
        fm1_enc_take(panel.enc[k]);
    pg_on = 0;
    lcd_fill(0, 0, 240, 240, T_BG);
    ui.force = 1;
}

static uint32_t pg_button(uint32_t matrix_id)
{
    switch (panel_btn_of(matrix_id)) {
    case B_OCTDN: return PA_B_LEFT;
    case B_OCTUP: return PA_B_RIGHT;
    case B_PLAY: return PA_B_OK;
    case B_HOME: return PA_B_BACK;
    case B_SCL: return PA_B_ALT;
    default: return PA_NB;
    }
}

/* main.c: 1 = the game took this frame (the UI is skipped) */
static int games_poll(uint32_t frame_t0)
{
    uint32_t pressed, released, cur, tapped, k;
    if (!pg_on) {
        if (pg_boot_done)
            return 0;
        pg_boot_done = 1;                               /* only right after power-on: HOME held through the splash */
        if (!((fm1_in.buttons >> panel.btn[B_HOME]) & 1u))
            return 0;
        pg_enter();
        return 1;
    }
    pressed = fm1_input_edges(&released);
    if (pg_wait_release) {                              /* the HOME that brought us here is not BACK */
        if (fm1_in.buttons == 0u)
            pg_wait_release = 0;
        pressed = released = 0;
    }
    for (k = 0; k < 14u; k++) {
        if ((pressed >> k) & 1u) pa_button(pg_button(k), 1);
        if ((released >> k) & 1u) pa_button(pg_button(k), 0);
    }
    cur = fm1_in.notes & 0x7FFFFFFu;
    tapped = fm1_input_note_edges();
    for (k = 0; k < PA_KEYS; k++) {
        uint32_t was = (pg_notes_prev >> k) & 1u, is = (cur >> k) & 1u, tap = (tapped >> k) & 1u;
        if (was && (!is || tap)) pa_key(k, 0);          /* (let go, or let go and pressed again within a frame) */
        if (is && (!was || tap)) pa_key(k, 1);
        if (!was && !is && tap) { pa_key(k, 1); pa_key(k, 0); }   /* a tap shorter than a frame */
    }
    pg_notes_prev = cur;
    pa_enc(0, fm1_enc_take(panel.enc[EN_SELECT]) * panel.dir[EN_SELECT] +
              fm1_enc_take(panel.enc[EN_PRESET]) * panel.dir[EN_PRESET]);
    pa_enc(1, fm1_enc_take(panel.enc[EN_ALGO]) * panel.dir[EN_ALGO]);
    for (k = EN_K1; k <= EN_K4; k++)
        fm1_enc_take(panel.enc[k]);                     /* (not the game's: they must not pile up for the UI) */
    if (!pa_tick(fm1_ms)) {
        pg_exit();
        return 1;
    }
    pa_render(0);
    pg_leds(pa_leds());
    while (fm1_ms - frame_t0 < 16u)                     /* ~60 frames/s at most, as the UI */
        ;
    return 1;
}
#else
static int games_poll(uint32_t frame_t0) { (void)frame_t0; return 0; }
#endif
