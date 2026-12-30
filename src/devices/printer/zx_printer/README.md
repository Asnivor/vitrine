<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ZX Printer

Sinclair's ZX Printer (1981): 256 dots across aluminium-coated paper, for the ZX81 and the Spectrum (`docs/zx-printer.md`).
Timex's TS2040 and Alphacom's 32 answer the same way.

Ported from Fuse's `printer.c` (GPL-2.0-or-later; the commit is in the source), after Ian Collier's xz80, with a dot burnt when the
stylus was on for long enough in it. The machine gives the length of its frame and how many of its clock's cycles the stylus
takes over a dot: 440 for the Spectrum's 3.5 MHz, 408 for the ZX81's 3.25 MHz.

Tests: `src/cores/zxspectrum/tests/zx_printer_tests.cpp` and `src/cores/zx81/tests/zx81_expansion_tests.cpp`.
