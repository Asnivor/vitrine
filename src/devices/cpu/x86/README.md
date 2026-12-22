<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# x86, shared

What every x86 CPU here uses. The CPUs themselves are in their own folders (`i8086/` and so on); [docs/x86.md](../../../../docs/x86.md)
says why they are split that way.

- `x86_common.h`: the FLAGS bits, the bus cycles as S2:S0 encode them, the parity table.
- `x86_disassembler.*`: one disassembler for all of them, from the 8086 to the 80486 and the V20's extra instructions, with
  the 8087's. `disassemble_x86(offset, read, model, code32)` reads through offsets of the code segment, so the caller
  adds the base. Vitrine's own, written from Intel's and NEC's manuals.
- `tests/moo_reader.*`: reads the SingleStepTests suites' file format (MOO), for every CPU's tests.
- `tests/sst_808x.h`: runs those suites on the CPUs with the 8086's bus, clock by clock.
- `tests/x86_disassembler_tests.cpp`: known encodings, and the length of every instruction in the suites.
