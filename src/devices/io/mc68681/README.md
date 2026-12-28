<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC68681 DUART

Motorola's dual serial chip with a counter and two ports of pins, and Signetics' SCN2681, which is the same without the
interrupt vector register. The Micro Craft Dimension 68000 has one (`cores/dim68k`): the keyboard on channel A, the
serial port on channel B, the printer's data on the output pins.

- `mc68681.h`, `mc68681.cpp`: `Mc68681`. Written for Vitrine from the data sheet; nothing is ported.
- Time is the machine's clock (`run_to`). A character written is sent in the time its baud rate and length give, and
  comes out of `take_sent()`; `receive()` puts one in the channel's room for three.
- The counter counts the crystal or a sixteenth of it, down from its preset in the counter modes and as a square wave
  of twice the preset in the timer modes, and sets its bit in the interrupt status.
- `irq()` is the interrupt status under the mask.
- Not modelled: the line's bits (parity and framing errors, breaks), the multidrop mode, automatic echo and remote
  loop-back, the counter's other clock sources (taken as a sixteenth of the crystal), the output pins' other uses (OPCR
  is kept, not acted on), baud rates from the timer or a pin (taken as 9600).
- Tests: `tests/mc68681_tests.cpp`, tag `[mc68681]`.
