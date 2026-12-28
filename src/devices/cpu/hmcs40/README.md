<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hitachi HMCS40 family

The four-bit one-chip processors HMCS43, 44A, 45A, 46C and 47A (HD38750, HD38800, HD38820 and their CMOS and low-power versions):
fluorescent tabletop games by Bandai, Coleco, Entex, Gakken and Tomy, and many chess computers. `Hmcs40<Link>` is a class template
over the chip's pins, an instruction at a time, with its timer and its two interrupt inputs.

- `hmcs40.h`: the processor, derived from MAME's `src/devices/cpu/hmcs40/` (BSD-3-Clause, hap; see `THIRD-PARTY-NOTICES.md`).
- `hmcs40_disassembler.*`: Hitachi's mnemonics. Vitrine's own.

Not here: the HMCS42 (no B register, less memory), the LCD-III and LCD-IV with a display's driver, the pin HLT, and the factory's
test programs. Which instructions hold an interrupt back is known only for LPU and CAL, as in MAME.

Tests: `tests/hmcs40_tests.cpp` (`[hmcs40]`). The games of `src/cores/vfdgames` run it too.
