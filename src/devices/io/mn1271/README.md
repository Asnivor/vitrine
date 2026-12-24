<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Matsushita MN1271

The I/O chip of the National JR-200: four ports of 8 bits, three interrupt lines that detect an edge, a serial
transmitter and receiver, and six timers.

| Registers | What they are |
|---|---|
| 00-07 | the ports A to D: a direction (a set bit is an output), then the data |
| 08-0A | the interrupt lines: which edge, their levels, the edges seen (reading clears them) |
| 0B-0D | the serial port: two control and status registers and the data |
| 0E-15 | the timers A to D of 8 bits: a control register and the count |
| 16-1B | the timers E and F of 16 bits: a control register and the count, high byte first |
| 1C-1F | the interrupts pending and those enabled |

A timer counts the CPU's clock, by 8, 64 or 256 at choice (E and F: by 8), from its count down past zero, and starts
again. Its flag is bit 5 of its control register, which reading clears; its wave changes at each underflow, so its tone
is the clock over twice the divider and the count and one. The machine hears C, D and F. Timer A's wave clocks the
transmitter, which sends the lowest bit first and inverted.

## Where it comes from

Written for Vitrine from Enri's register tables in the JR-200's notes (cmpslv3.stars.ne.jp). What they leave open was
worked out from the JR-200's ROM: that reading a timer's control register clears its flag, that writing it starts the
count again, the order of the serial bits, and that the enables in 1Eh and 1Fh alone let an interrupt through (BASIC
leaves bit 6 of timer E's control clear and relies on its interrupt).

## Not done

The receiver and the UART mode, which only the RS-232C option uses; the serial interrupt; the pulse outputs of the
interrupt lines; the output modes that Enri's tables mark as unknown.

## Tests

`tests/mn1271_tests.cpp`. The tones and the tape's signal are also checked with the core, `src/cores/jr200/tests/`.
