<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# National Semiconductor SC/MP

The processor of the Science of Cambridge MK14 (as the INS8060, the SC/MP II) and of National's own Introkit.
`Scmp<Link>` is a class template over the machine's bus, an instruction at a time.

- `scmp.h`: the CPU. Its instructions and their times come from MAME's `src/devices/cpu/scmp/scmp.cpp` (BSD-3-Clause,
  Miodrag Milanovic), checked against National's *SC/MP Technical Description* and *SC/MP Microprocessor Applications
  Handbook*.
- `scmp_disassembler.*`: National's mnemonics, with the addresses worked out. Vitrine's own.

What differs from MAME, by National's manuals: decimal addition carries out of a lower digit whose sum passes 15 (9 + 8 is
17); IEN and CAS let one more instruction run before an interrupt; CAS doesn't write the two sense bits.

HALT doesn't stop the CPU by itself: it gives a pulse that a board may use for that (`halt_pulse()`).

Multiprocessor bus sharing (NENIN, NENOUT) and NHOLD are not here; no machine in Vitrine needs them.

Tests: `tests/scmp_tests.cpp` (`[scmp]`). The MK14's monitor and games run it in that core's tests.
