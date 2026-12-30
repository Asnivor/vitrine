<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple II parallel interface card

Apple's Parallel Printer Interface Card (1977) with a printer on it, for the slots of the II to the IIe.

## Origin

Ported from MAME's `src/devices/bus/a2bus/a2pic.cpp` (BSD-3-Clause, Vas Crabb). The printer is ours.

## What it does

- A write to port 0 or 8 latches the byte and strobes it, once the program has read the card's firmware (which the
  card takes to mean that its own program is running); port 2 strobes the same byte again.
- Port 3 gives the printer's lines (ready, with paper, no fault), port 4 the acknowledgement in bit 7.
- The firmware's upper half (the switch's "parallel printer" program). Its 256 bytes move with the acknowledgement
  latch, so that a loop in them waits for the printer without a branch.
- The printer takes a byte in 100 microseconds. It keeps seven bits of each, since Apple's text has bit 7 set, except in
  an Epson's graphics (ESC K, L, Y, Z and `*`), whose bytes come whole.

Not modelled: the switches for the lines' polarity and the strobe's length, and interrupts, which the card has off as
sold.

## Firmware

`341-0057.7b` (512 bytes). Apple's, not redistributable.

## Tests

`tests/parallel_card_tests.cpp`, and the Apple II's tests print with it from BASIC (`PR#1`).
