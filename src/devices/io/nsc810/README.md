<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# National Semiconductor NSC810

The companion of the NSC800 in the Husky Hunters (`src/cores/husky`): ports A and B of eight lines and C of six, each line
an input or an output, with registers that set or clear single bits; and two 16-bit timers.

- Written for Vitrine, with the registers' places from MAME's `nsc810.cpp` (BSD-3-Clause, Barry Rodewald;
  `licenses/MAME-husky-BSD-3-Clause.txt`) and the timers' modes from National Semiconductor's NSC800 family data.
- A timer raises its output at the end of its count and starts again. In the counting modes, reading the count lowers the
  output; stopping a timer lowers it too, and keeps the count for the next start unless the modulus is written; the one-shot (timer 0) waits for a falling edge on its gate; the square wave turns over at each end.
- `advance()` takes clocks of the timers' input and says which outputs rose; the machine makes its interrupts of them.
- Not modelled: the 128 bytes of RAM, port A's strobed modes, the gate in modes other than the one-shot, and an output's
  polarity bit.
- Tests: `tests/nsc810_tests.cpp`, tag `[nsc810]`.
