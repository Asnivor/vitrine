<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Game Master (`gamemaster`)

Hartung's Game Master of 1990, a cheap handheld with a display of dots and cartridges, sold as the Systema 2000 and under other names too. Eighteen
games are known. It does nothing without a cartridge.

## The machine

| Address | What |
|---|---|
| 0000-0FFF | the processor's ROM |
| 4000-7FFF | 2K of RAM and the two display drivers, whichever port C selects; an odd address is a driver's data |
| 8000-FFFF | the cartridge, 8K to 32K |
| FF00-FFFF | 256 bytes of RAM in the processor, over the cartridge |

A uPD78C11 at 12 MHz, three periods to a state. Two SED1520s drive 61 by 64 dots: the first the upper 32 lines, the second the lower.

Port A reads the controls, low: right, left, down, up, B, A, SELECT, START from bit 0. Port C's bit 0 selects the RAM, bits 1 and 2 the drivers, and
bit 4 is the loudspeaker, which the processor's timer can turn by itself. Nobody knows of a use for port B.

**Settings:** the volume. The machine has no video signal, so a frame here is a sixtieth of a second. The dots follow with a short delay, as
liquid crystal does; how long is a guess.

## Playing

The arrow keys; Z and X for B and A, Return for START, Backspace for SELECT; or a gamepad.

## Open

- The processor's serial port, analogue inputs and counter pins aren't there; no known game is said to use them.
- Whether the glass heeds the drivers' first line and the order of their columns: the first is heeded here, the second isn't.
- The contrast control and the batteries' voltage.
- The processor's ROM and the cartridges were not at hand yet.

## Checked

- `tests/roms/gamemaster`, a ROM of our own: both memories, a cartridge, the 16 bit arithmetic, the timer and the event counter, the sound, every
  letter through the drivers, each control.
- `[upd7810]`, `[sed1520]`.

## Sources

MAME's `src/mame/handheld/gmaster.cpp` (GPL-2.0-or-later, Peter Trauner and hap), its uPD7810 family and SED1520 (BSD-3-Clause); the
[processor's README](../src/devices/cpu/upd7810/README.md).
