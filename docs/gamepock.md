<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Game Pocket Computer (`gamepock`)

Epoch's Game Pocket Computer (ゲームポケコン) of 1984, a handheld with a display of dots and cartridges, five years before the Game Boy. Five
games were sold for it. Without a cartridge it has a drawing program and a sliding puzzle of its own.

## The machine

| Address | What |
|---|---|
| 0000-0FFF | the processor's ROM |
| 4000-BFFF | the cartridge; the known ones have 8K or 16K |
| C000-C7FF | 2K of RAM, again at C800 |
| FF80-FFFF | 128 bytes of RAM in the processor |

A uPD78C06 at 6 MHz, four periods to a state. Three HD44102s drive 75 by 64 dots: the first the upper left 50 columns, from the right; the second
the lower left; the third the 25 columns on the right, its lower half in columns 25 to 49.

Port A: bits 7 and 6 choose a line of the controls, bits 5 to 3 the display's drivers, bit 2 says that a byte is data, and as bit 1 falls the
drivers take it from port B. Port C reads the controls, low. The sound is the processor's timer turning its pin.

**Settings:** the volume and LCD contrast. The machine has no video signal, so a frame here is a sixtieth of a second. The dots follow
with a short delay, as liquid crystal does; how long is a guess.

## Playing

The arrow keys; A, S, Z and X for the four buttons as they lie, Return for START, Backspace for SELECT; or a gamepad. A cartridge takes about three
seconds to start.

## Notes

- The instructions that the uPD78C06 lacks do what a uPD7801 does here.

## Open items

In the issue tracker, under [`core: gamepock`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+gamepock%22).

## Checked

- `tests/roms/gamepock`, a ROM of our own: both memories, a cartridge, the timer, the sound, every dot's place through the drivers, each control.
- `[gamepock]`: the five games (local). All were also looked at: titles and first screens.

## Sources

MAME's `src/mame/epoch/gamepock.cpp` (BSD-3-Clause, Wilbert Pol and hap) and its uPD78C06; the [processor's
README](../src/devices/cpu/upd7801/README.md).
