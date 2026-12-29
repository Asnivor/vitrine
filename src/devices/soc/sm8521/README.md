<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sharp SM8521

`Sm8521<Board>` in sm8521.h is the chip that nearly is the Game.com: an SM8500 (`devices/cpu/sm8500`) with 1K of RAM and
4K of ROM, eight interrupts, four ports, two timers, a clock timer, a watchdog, an MMU for 2 MB, a serial port, sound,
and a controller for a liquid crystal display that also moves rectangles. The 16K of video RAM, which are chips of their
own on a board, are inside the class. The Board has the ROM outside and the pins; the comment above the class lists its
functions.

| File | What is in it |
|---|---|
| `sm8521.h` | everything but the sound |
| `sm8521_sound.h`, `.cpp` | two waves, the noise, the converter |

It is written after Sharp's data sheet. The transfers' modes and pages, and which bit chooses the greys, are checked
against MAME @ db241df3f0 `src/mame/tiger/gamecom_m.cpp` and `gamecom_v.cpp` (BSD-3-Clause, Wilbert Pol, Robbbert).

Time is in clocks of the main crystal, 11.0592 MHz on the Game.com. The processor runs at a half of it at best, and at a
thirty-second after a reset.

## Not known

- How long a transfer takes. Ours reads and writes four dots at a time, each in two of the processor's fastest cycles.
- How the noise is made. Ours is a shift register of 15 bits.
- What the converter gives while it is off. Ours stays in the middle, which makes no click.
- The time from a STOP to the next instruction when only the clock changes. Ours takes none.

## Open

- The serial port sends to nobody and receives nothing. The Game.com's cable and modem would be there.
- The capture of a timer by a pin, and a timer's output at the fourth port.
- The timers don't count while the chip is stopped, whichever clock they have.
