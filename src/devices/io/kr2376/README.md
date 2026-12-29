<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# KR2376

SMC's keyboard encoder of 1975 (also General Instrument's AY-5-2376), with the standard codes or the -12's: a matrix of 8 x 11 keys in, the last key's ASCII code and a strobe
out. The Transam Triton's keyboard has a -12, the
Powertran Cortex's a standard one. The Z80NE's keyboard has codes of its own, given as a `Mask`.

- Origin: the codes from MAME `src/devices/machine/kr2376.cpp` (BSD-3-Clause, Roberto Lavarone); the rest is Vitrine's.
- The machine gives it its keys once a frame; the scanning's own delay isn't modelled.
- Tests: `tests/kr2376_tests.cpp` (`[kr2376]`).
