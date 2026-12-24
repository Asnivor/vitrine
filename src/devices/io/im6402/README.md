<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intersil IM6402

The CMOS UART of the TRS-80 Model 100 and Tandy 102 (`src/cores/m100`), which has pins in place of registers.

- `im6402.h`, `im6402.cpp`: our own, from Intersil's data sheet; a character at a time, as `devices/io/i8251`.
- Left out: framing and parity errors, which nothing here makes, and the tristate pins.
- Tests: `tests/im6402_tests.cpp`, tag `[im6402]`.
