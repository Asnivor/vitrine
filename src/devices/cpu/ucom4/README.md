<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NEC uCOM-4 family

The four-bit one-chip processors uPD553 (and 546 and 650), uPD557L and uPD552: fluorescent handheld and tabletop games by Bambino,
Bandai, Epoch and Tomy. `Ucom4<Link>` is a class template over the chip's pins, an instruction at a time, with its timer and its
interrupt input.

- `ucom4.h`: the processor, derived from MAME's `src/devices/cpu/ucom4/` (BSD-3-Clause, hap; see `THIRD-PARTY-NOTICES.md`).
- `ucom4_disassembler.*`: NEC's mnemonics. Vitrine's own.

Not known, as in MAME: what a uCOM-44 does with the uCOM-43's instructions (nothing here), whether the interrupt goes by the pin's
edge or its level (the edge here), and what a port that a chip lacks reads as.

Tests: `tests/ucom4_tests.cpp` (`[ucom4]`). The games of `src/cores/vfdgames` run it too.
