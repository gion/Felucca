# PENTARCADE: music games inside Felucca, for the M-VAVE FM-1

Four small games that you win by playing the right notes. They are built into Felucca 1.8.4 (Leo Kuroshita's custom
FM-1 firmware). Felucca's sound engine keeps running while you play.

| Game | How it plays |
| --- | --- |
| **FLAP** | The bird flies at the height of the key you hold: a higher key means a higher bird, and when you let go it sinks. The gaps in the gates follow a melody, so if you fly through them you are playing the tune. It starts with *Amazing Grace* (public domain), then becomes an endless melody that keeps getting faster. |
| **ECHO** | The game sings a short phrase, and each note puts a platform at its height. Play the phrase back and the singer hops along the platforms. Every third round is a **GUESS** round (the Bobby McFerrin moment): the phrase is a pattern, and you play only the missing next note. |
| **RACE** | The band plays I–V–vi–IV. The road's three lanes are the root, third and fifth of the chord that is playing, and they change every bar. Play a chord tone (in any octave) to steer into its lane and get a boost. A note outside the chord makes the car skid. |
| **JAM** | No score and no wrong notes. With **BLACK KEYS**, any black key sounds good over the band. What you play scrolls past as a piano roll, and every note sets off a small firework. |

The scale is set in the menu (SCL or the ALGORITHM knob). It can be **BLACK KEYS** (F♯ pentatonic), **C PENTATONIC** or
**C MAJOR**. A small keyboard at the bottom of the screen shows the in-scale keys, the keys you hold and the next
target. The key LEDs show the target too.

## Controls on the FM-1

| | |
| --- | --- |
| **Enter** | hold **HOME** while you power on, until the PENTARCADE title appears |
| OCT− / OCT+ or SELECT | choose a game |
| SCL or ALGORITHM | change the scale |
| PLAY | start / play again (in ECHO: hear the phrase again) |
| HOME | go back to the game menu; in the menu, return to Felucca |
| the 27 keys | play |

## Sound

While PENTARCADE runs, Felucca's UI is paused but its audio is not:

- The keys play **track 3**. In Felucca's default project that is LOFI PULSE LEAD.
- The game's band plays **track 2** (pad), **track 4** (drums: GM notes 36, 38, 42 and 45) and **track 1** (bass).
  The band reaches these tracks through Felucca's MIDI IN queue, as an external controller would.

So the games sound like whatever presets are loaded on those tracks. Change them in Felucca first, and PENTARCADE
plays with them. When you leave, the selected track and octave go back to how they were. The sequencer is stopped
when a game starts.

## Code

```
firmware/src/pentarcade/          the game core: portable C, no floats, no libc, no heap (GPL-3.0-only)
  pentarcade.h  pentarcade.c      menu and dispatch      pa_gfx.c   120x120 frame, font, tile-diff panel updates
  pa_music.c                      scales, notes, chords  pa_flap.c  pa_echo.c  pa_race.c  pa_jam.c
firmware/src/pentarcade_glue.c    the FM-1 side: keys, buttons, knobs, LEDs, panel, notes to the tracks
firmware/src/main.c               +3 lines: the include, and `if (games_poll(m)) continue;` in the main loop
```

The frame is 120×120 with 16 colours, drawn at 2× on the 240×240 panel. Only the 16×16 tiles that changed since the
last frame are sent, so most frames cost a few ms of SPI and a full redraw costs about 77 ms. The frame and the
strip buffers (about 22 KB) are in Felucca's `.pool` section.

## Web simulator

```
web/pentarcade/build.sh     # build/pentarcade-sim.html: one self-contained page (clang with the wasm32 target)
```

The page runs the same core, compiled to WebAssembly. It has an on-screen FM-1 with mouse and touch keys, your
computer keyboard, and Web MIDI for any controller. The sound is a small Web Audio stand-in for Felucca's engines.
It also shows how many KB each frame would send to the FM-1's panel. `web/pentarcade/headless.c` plays every
game automatically and saves screenshots (`cc -fsanitize=address,undefined headless.c`).

## Firmware build

Build it the way Felucca builds (see BUILDING.md: the JieLi toolchain, the AC79 SDK, Docker on macOS):

```
./build.sh                  # build/felucca.fwsc
```

Install it with Felucca's web installer, or with `tools/fm1_install.py`. The way back to stock is the same as for
Felucca: M-VAVE's updater, or the installer's "Return to official firmware". `FELUCCA_GAMES=0` (a `-D` in
`tools/build.py`'s CFLAGS) builds Felucca without the games.

## Status

- The game core has been tested headless (all games, all three scales, under ASan/UBSan) and in the web simulator.
- The glue has been compile-checked against Felucca's signatures, but **it has not been built with the JieLi
  toolchain or run on an FM-1 yet**. Things to check on the first flash:
  - the link fits (the `.pool` budget);
  - the colours are right, i.e. the byte order (`PA_SWAP565`);
  - the band reaches tracks 1, 2 and 4 with MIDI IN at its default, CH1-4;
  - the LEDs light the target keys.
