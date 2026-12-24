# Tesla Ondra SPO 186

Core id `ondra`: the small school and home computer that Tesla Liberec made in Czechoslovakia from 1985.

## 1. Status

Written and first run 2026-12-24. Tapes of ViLi, MIKOS and Ondra+ load. No machine was at hand to compare with.

- **Systems.** Tesla's MIKOS, also with BASIC in ROM, ViLi in two versions, and Ondra+.
- **Picture.** 320 dots by up to 255 lines, read out of the memory while the CPU stands.
- **Sound.** The seven tones, and the Melodik box.
- **Tape.** ViLi's files as its own signal, WAV and CSW; recording. Loads are accelerated by default.
- **Services.** Memory domains, registers, Z80 disassembler, tracer and hooks, on-screen keyboard, tape panel, printer.

## 2. The machines

| `model` | ROM (`rom`) | |
|---|---|---|
| `vili` | `vili`, `vili27`, `plus` | The system of 1987, which most games need |
| `tesla` | `tesla`, `basic` | MIKOS, as sold. Its tapes have another format |

A preset adds the Ondra+ ROM and the Melodik.

## 3. The hardware as emulated

- **Clock.** 8 MHz for the dots; the Z80 has a quarter. A line is 128 CPU cycles and a frame 312 lines, so 50.08 Hz.
- **Memory.** 64K of RAM. The ROM is at &0000 to &3FFF and the keyboard at &E000 to &FFFF, each until it is switched off.
- **Picture.** It ends the frame. While it is drawn its counters have the bus and the CPU stands, so a program runs only
  in the lines above it. Its height is what an input from a port leaves in the 8253: a lower picture gives a faster
  program. It is kept in columns from &FF00 down.
- **Outputs.** Each has an address line of its own: 3 the picture, ROM, keyboard, tape output and the 8253's register; 1
  the printer socket's data; 0 the lamps, printer strobe, tape motor and tone.
- **Tone.** A multivibrator whose pitch three bits choose through diodes. Its wave is not square: one recorded period of
  each tone is repeated.
- **Melodik.** An SN76489 at 2 MHz in the printer socket.
- **Keyboard.** Ten lines of five contacts. Three shifts give capitals, digits and signs, and ČS the accents.
- **Joystick.** Its contacts are right, left, up, down and fire from bit 0, as the ROM's own table has them. MAME's order
  differs.

## 4. Firmware

All local only. The ids, sizes and SHA-1s are in [firmware.md](firmware.md).

**Ondra+ doesn't ship**, though its author, 72ka, publishes it under the MIT licence (github.com/72ka/Tesla_Ondra). The
page there says that it is based on the SSM ROM of 1987, which is ViLi, and on BASIC EXP 5.0/G, and the author's article
tells how the BASIC was taken apart, changed and packed for it. Nearly all the bytes of ViLi 2.7 are in it. The licence is
the author's for the author's own part; neither page names a permission from those who wrote ViLi or the BASIC.

## 5. Controls

"Key ..." buttons carry the keyboard's legends. On the host: Tab is the shift for digits, the left Alt that for signs, the
right Alt ČS, and Backspace the left arrow, which deletes. `P1 Right`, `P1 Left`, `P1 Up`, `P1 Down` and `P1 Fire` are the
joystick, `NMI` the button on the case that stops a program. Then the tape's buttons, `Reset` and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `vili` | |
| `rom` | sync | by model | Five systems |
| `socket` | sync | `none` | `printer` or `melodik` |
| `accelerate` | sync | on | Shortens the loaders' waiting loops |
| `volume`, `melodik_volume`, `tape_volume` | cosmetic | 75, 75, 0 | |

## 7. Media

| Slot | Files |
|---|---|
| Tape | `.tap` (ViLi's blocks), `.bin` (a program for the OndraSD card reader), `.wav`, `.csw` |

- **ViLi:** Play and any key.
- **Ondra+:** the menu's second line, Enter and Play.
- **MIKOS:** `L` and Enter, Enter again when it asks, and Play. A program that doesn't start by itself needs `G` and its
  address, which the shelf doesn't know.
- The shelf types each of these by the ROM.
- MIKOS's tapes are kept as recordings: its blocks have no file format here.

## 8. Checked with

- **ViLi:** Jetpac, Galaxians, Jet Set Willy, Tenebra, Falling Blocks, Bratrstvo kočičí pracky and Ondra mezi balvany load
  from `.tap` or `.wav` and start, Falling Blocks and Ondra mezi balvany from `.bin` too. The screen is black while a tape
  loads: the ROM stops the picture.
- **MIKOS:** BASIC EXP and TEDIT load from recordings and start; Česká abeceda and Balvany load and return to the prompt.
  Tool 80's first part loads, then the screen stays black.
- **BASIC in ROM** and Ondra+'s menu appear, and Ondra+ loads from tape.


Tests: `[ondra]` (`src/cores/ondra/tests/`) and `[ondra_tap]`. Those marked "(local)" need the firmware. `tests/roms/ondra` is our own
test ROM, which needs none.

## 9. Not done

- **Typed signs** other than digits, which are on the letters' keys.
- **Tool 80** for MIKOS stops with a black screen after its first part: open.
- **The network** that ViLi and OndraSD load through, and the 4 MHz modification that Ondra+ knows.

## 10. References

- The machine's schematic.
- JOndra and the Ondra emulator (GPL-3.0, omikron88): the picture's timing and the tape's signals as behaviour; the
  recorded tones are JOndra's (`tone_periods.cpp`).
- MAME `src/mame/tesla/ondra.cpp` (BSD-3-Clause, Miodrag Milanovic): the firmware set. No code was taken.
- 72ka's pages on Ondra+: github.com/72ka/Tesla_Ondra and "ONDRA+, návrat do budoucnosti roku 1987", ondraspo186.cz.
