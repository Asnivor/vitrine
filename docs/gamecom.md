<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Tiger Game.com

Core `gamecom`, in `src/cores/gamecom/`. Models: `gamecom` (1997, two cartridge slots) and `pocket` (the Pocket Pro, one
slot). Both run the same two ROMs here: no separate dump of the Pocket Pro's is known to us.

## The machine

| Part | Where |
|---|---|
| Sharp SM8521: processor, display, sound, timers, ports | `devices/soc/sm8521`, `devices/cpu/sm8500` |
| Its own ROM of 4K, the console's of 256K | firmware `gamecom.internal`, `gamecom.external` |
| 8K of RAM with a battery | kept as `console gamecom` or `console pocket` |

The display's lines stand upright: line n of the chip is column n of the picture, 200 of them with 160 dots each. The
console's program sets 207 lines of 640 clocks, 83.5 pictures a second, and a frame of the core is one of them. A program
that sets the display otherwise, or switches it off, gets frames of another length.

The keys and the touch panel are one matrix. The second and third port pull fourteen columns low, one at a time; the first
port and two bits of the second read ten lines. Thirteen columns are the panel's cells of 16 by 16 dots, the fourteenth
has the buttons. The power button and D are read while no column is low. The wiring is MAME's.

The pen is a pair of axes, `P1 Pen X` and `P1 Pen Y`, in dots of the picture, with `P1 Pen` to press it down.

The fourth port's upper bits choose the slot. A cartridge of 1.75 MB is seen from 256K on, as the console's own ROM
covers what is below; smaller ones repeat.

## Checked

- `tests/roms/gamecom` has a stand-in for both ROMs and a cartridge.
- `[gamecom]` runs the real ROMs and the local cartridges.
- By eye, 29 December 2026: the console's menu and all 23 cartridges start, on both models; the pen opens the menu's
  entries; with two cartridges in, the menu shows both labels.

## Notes

- What isn't known of the chip: see its README.

## Open items

In the issue tracker, under [`core: gamecom`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+gamecom%22).
