<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari 7800 (`atari7800`)

Atari's console of 1986 (shown in 1984): a 6502 at 1.79 MHz, 4K of RAM, MARIA for the picture, and a 2600's TIA and RIOT, for the sound and the
controllers and to play the 2600's cartridges.

## Models

| Value | Console |
|---|---|
| `ntsc` | Atari 7800, America |
| `pal` | Atari 7800, Europe, which has Asteroids built in |

## How it works here

- **The clock** is MARIA's, 7.16 MHz. A cycle of the processor takes four of its clocks, or six when it reaches the TIA or the RIOT. MARIA halts it for as
  long as its lists take to read; the picture is drawn as far as the beam is whenever a register changes.
- **The console ROM** is optional. With it the console starts as the real one does, checks the cartridge's signature (America only) and makes itself a
  2600 for a cartridge that hasn't one. Without it, or with the setting off, the cartridge starts at once in the mode that Vitrine finds by the image.
- **Cartridges**: up to 64K without banks, Atari's banked board with RAM or a POKEY, the nine-bank one, Activision's and Absolute's, and the RAM of
  Rescue on Fractalus. Which it is comes from the header of an `.a78` file, or from a table of the games and the size. Every 2600 cartridge that the
  `atari2600` core takes works too, with its controllers.
- **Controllers**: the ProLine joystick or the European pad with two buttons, which programs can also read as one; the light gun, which the games made
  for it get by themselves, and which follows the mouse; and all of the 2600's.
- **The High Score Cartridge** is a setting. It needs its own ROM and keeps its scores as save RAM.
- The start screen's Pause key is the console's Pause, which a 2600 game sees as the switch for black and white.

## Open

- The expansion module (XM) with its YM2151 and 128K of RAM; the bank sets and the Souper board of new games. An `.a78` header that asks for them is
  played without.
- The composite picture's false colours in the modes of 320 dots.
- MARIA reads a line's lists in one go: a register that a program changes in the middle of that works from the next line.
- The keyboard and the other things of the cancelled computer version.

## Checked

- `tests/roms/atari7800`, a cartridge and a console ROM of our own: the control register and its lock, both parts of the RAM, the loops that MARIA's DMA
  leaves, the lines and interrupts of a picture, all of its modes, the holes, sounds, every button; as a 2600 the `atari2600` core's test cartridge.
- `[maria]`: the chip by itself. `[atari7800]`: the boards, the header, and real cartridges of each board (local).

## Sources

BizHawk's `Consoles/Atari/A7800Hawk` (MIT); MAME's `src/mame/atari/a7800.cpp`, `maria.cpp`, `src/devices/bus/a7800/` (BSD-3-Clause; Dan Boris, Fabio
Priuli, Mike Saarna, Robert Tuccitto) and `hash/a7800.xml` for the boards of the games.
