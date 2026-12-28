<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple II mouse card

Apple's mouse interface card (1983) for the slots of the II to the IIe: a 68705P3 that counts the mouse's steps, a 6821
between it and the bus, and 2 KB of firmware shown a page at a time.

## Origin

Ported from MAME's `src/devices/bus/a2bus/mouse.cpp` (BSD-3-Clause, R. Belmont) for how the chips are connected.
Vitrine adds what follows from the two programs on the card:

- The microcontroller runs at half the bus's speed. Its timer's constants come to 8515 of its cycles, one frame.
- The 6821's PB0 is the opposite of D0 on the bus when $CFFF was last read. The firmware draws two dots on the last line
  of a blank picture and waits until it sees both, 16 cycles apart, to start the frame timer with the beam. (MAME
  passes this over.)
- A mouse step each 8 scanlines at most, so that the microcontroller's loop, about 7 lines long when it has both
  directions to count, sees them all.

## Firmware

`341-0270-c.4b` (2 KB, the 6502's) and `341-0269.2b` (2 KB, the 68705P3's). Both are Apple's and not redistributable.

## Tests

`tests/mouse_card_tests.cpp` has the ports and the lines with a small program of ours. The Apple II's tests use the
card with its own firmware, from BASIC.
