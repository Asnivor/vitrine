<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# My Vision (`myvision`)

Nichibutsu's My Vision KH-1000 of 1983, sold in Japan for board games. Its keys are on the case: fourteen in a row, as many as a mahjong
hand has tiles, with a stick of four ways (A to D) and a button (E) above them. There are no controllers and no second player's keys.

## The machine

| Address | What |
|---|---|
| 0000-5FFF | cartridge, 16K or 24K; the console has no ROM |
| A000-A7FF | 2K of RAM |
| E000, E002 | TMS9918A, with 16K of its own; its interrupt is the Z80's |

A Z80 at 3.58 MHz, and an AY-3-8910 at half that at the ports 0 (address), 1 (write) and 2 (read). Port B's upper four bits choose a line
of the keys, low, and port A reads it.

## Playing

The arrow keys and Space, or a gamepad's stick and A. The keys 1 to 14 are 1 to 0, `-`, `=`, Backspace and Return; Return or Start (14)
starts most games. The on-screen keyboard has them all.

## Open

- The clock, the kind of video chip and the size of its memory are MAME's guesses. The Z80 has no wait states here.
- Whether the RAM and the chips' addresses repeat.
- *Mastermind* and *Reversi* aren't dumped, as far as is known. MAME's list also names 22 new games by Inufuto, which weren't at hand.
- A picture of the case as an on-screen keyboard.

## Checked

- `tests/roms/myvision`, a cartridge of our own: the memory, the picture, its interrupts, the sound chip and each key.
- `[myvision]`: the four cartridges at hand, *Gomoku Narabe Renju*, *Hanafuda*, *Mahjong* and *Tsumeshogi* (local).

## Sources

MAME's `src/mame/nichibutsu/myvision.cpp` (BSD-3-Clause, Wilbert Pol).
