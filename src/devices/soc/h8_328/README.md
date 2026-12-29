<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Hitachi H8/328

`H8328<Board>` in h8_328.h is an H8/300 (`devices/cpu/h8300`) with 24K of ROM, 1K of RAM, a free-running timer, two
timers of eight bits, a serial port, a converter and seven ports. The Board has the memory outside and the pins; the
comment above the class lists its functions. Time is in states of the chip's clock, half of the crystal's.

It is Vitrine's own. We had the hardware manual of the H8/330, a sister with 16K of ROM, whose registers and timers are
the same; the vectors and the timers' second set of clocks were compared with MAME @ db241df3f0
`src/devices/cpu/h8/h83337.cpp`. The sizes of the memories are those of the H8/328.

## Not known

- Which vector the converter has in this chip. Ours is 35, as in the H8/337; no program that we have uses it.

## Open

- Capture by pins, the pins' interrupts, and timers that count a pin's clock.
- The free-running timer's outputs.
- The serial port sends to nobody and receives nothing. Its synchronous mode is timed as the other one.
- The system control register's sleep that stops the clock: a `SLEEP` always waits with the clock running.
