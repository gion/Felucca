/* SPDX-License-Identifier: GPL-3.0-only
 * PENTARCADE: music games for the M-VAVE FM-1 (Felucca add-on) and its web simulator.
 * Portable core: no floats, no libc, no heap. The host (Felucca glue or the web sim) provides two
 * functions and drives the rest. Keys: k = 0 .. 26 is the FM-1's keyboard, F3 .. G5 (MIDI 53 + k). */
#ifndef PENTARCADE_H
#define PENTARCADE_H
#include <stdint.h>

/* abstract buttons (FM-1: OCT- OCT+ PLAY HOME SCL) */
enum { PA_B_LEFT, PA_B_RIGHT, PA_B_OK, PA_B_BACK, PA_B_ALT, PA_NB };
/* sound channels the game plays (FM-1: tracks 3, 2, 4, 1 of Felucca's default project) */
enum { PA_CH_LEAD, PA_CH_PAD, PA_CH_DRUM, PA_CH_BASS, PA_NCH };
/* GM drum notes the game uses on PA_CH_DRUM */
#define PA_KICK 36
#define PA_SNARE 38
#define PA_HAT 42
#define PA_TOM 45

/* ---- host -> game */
void pa_init(uint32_t seed, uint32_t now_ms);
void pa_key(uint32_t k, int down);             /* the player's key (the host already sounds it) */
void pa_button(uint32_t b, int down);
void pa_enc(uint32_t e, int32_t steps);        /* 0: SELECT (navigate), 1: ALGORITHM (scale) */
int pa_tick(uint32_t now_ms);                  /* game logic; 0 = the player left PENTARCADE */
uint32_t pa_render(int full);                  /* draws what changed; returns the bytes sent to the panel */
uint32_t pa_leds(void);                        /* key LEDs to light: bit k = key k */
void pa_all_off(void);                         /* release every note the game holds */

/* ---- game -> host */
void pa_host_note(uint32_t ch, uint32_t note, uint32_t vel);   /* vel 0: note off */
void pa_host_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px);  /* 240x240 RGB565 */
#endif
