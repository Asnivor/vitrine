<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# BBC Bridge Companion (`bbcbc`)

A console of 1985 that teaches contract bridge: made by Unicard, sold in Britain by Contemporary Chess Computers under the BBC's name. It has
twelve buttons, a television picture, no sound, and cartridges with lessons and hands to play.

## The machine

| Address | What |
|---|---|
| 0000-3FFF | the console's ROM |
| 4000-BFFF | the cartridge: 24K or 32K |
| E000-E7FF | 2K of RAM |

A Z80A at 3.56 MHz, a third of the picture's crystal of 10.6875 MHz. A TMS9129 with 16K of its own at the ports 80h and 81h draws a 50 Hz picture
and interrupts the Z80. It is the same to a program as the TMS9929A, whose code draws it here. A Z80 PIO is at every 32nd port below: port B's bits
4 to 6 choose a line of buttons, low, and bits 0 to 3 read it. Nothing is known to hang on port A.

**Settings:** the chip's colours, as measured or as the data manual gives them.

## Playing

The buttons are on the on-screen keyboard. On the PC's: A, S, D and F for PASS, NT, DBL and RDBL; Z, X, C and V or the arrows for the suits (hearts and
diamonds are also up and down); Return for START, Backspace for BACK, Space for the yellow button that says yes, N for the one that says no. A
gamepad has them all too.

## Open

- How the buttons lie on the real case: the on-screen keyboard follows the order in which MAME gives them keys.
- Whether the PIO's interrupt is connected. The ROM doesn't use it.

## Checked

- `tests/roms/bbcbc`, a ROM of our own in the console's place: both memories, the picture's modes, colours and interrupts, a cartridge, each button.
- `[bbcbc]`: eleven cartridges (local), whose menus were also looked at.

## Sources

MAME's `src/mame/misc/bbcbc.cpp` (BSD-3-Clause, Incog and Robbbert).
