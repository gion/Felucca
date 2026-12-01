/* SPDX-License-Identifier: GPL-3.0-only
 * PENTARCADE web simulator host: the same core the FM-1 runs, compiled to WebAssembly with no imports. The page
 * reads the 240x240 RGB565 frame and the note events from linear memory. */
#include "../../firmware/src/pentarcade/pentarcade.c"

#define EXPORT __attribute__((visibility("default")))

static uint16_t sim_fb[240 * 240];
static uint32_t sim_ev[512];
static uint32_t sim_nev, sim_bytes;

void *memset(void *d, int c, unsigned long n)
{
    uint8_t *p = (uint8_t *)d;
    while (n--) *p++ = (uint8_t)c;
    return d;
}
void *memcpy(void *d, const void *s, unsigned long n)
{
    uint8_t *p = (uint8_t *)d;
    const uint8_t *q = (const uint8_t *)s;
    while (n--) *p++ = *q++;
    return d;
}

void pa_host_note(uint32_t ch, uint32_t note, uint32_t vel)
{
    if (sim_nev < 512u)
        sim_ev[sim_nev++] = ch << 16 | note << 8 | vel;
}

void pa_host_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    uint32_t i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            sim_fb[(y + j) * 240u + x + i] = px[j * w + i];
}

EXPORT void sim_init(uint32_t seed, uint32_t now) { pa_init(seed, now); }
EXPORT void sim_key(uint32_t k, int down) { pa_key(k, down); }
EXPORT void sim_button(uint32_t b, int down) { pa_button(b, down); }
EXPORT void sim_enc(uint32_t e, int32_t s) { pa_enc(e, s); }
EXPORT int sim_tick(uint32_t now) { return pa_tick(now); }
EXPORT uint32_t sim_render(int full) { return sim_bytes = pa_render(full); }
EXPORT uint32_t sim_leds(void) { return pa_leds(); }
EXPORT uint16_t *sim_fb_ptr(void) { return sim_fb; }
EXPORT uint32_t *sim_ev_ptr(void) { return sim_ev; }
EXPORT uint32_t sim_ev_count(void) { uint32_t n = sim_nev; sim_nev = 0; return n; }
EXPORT void sim_all_off(void) { pa_all_off(); }
EXPORT uint32_t sim_inscale(void)
{
    uint32_t m = 0, k;
    for (k = 0; k < PA_KEYS; k++)
        if (pa_in_scale(k)) m |= 1u << k;
    return m;
}
