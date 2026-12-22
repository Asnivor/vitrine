<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# x86, shared

What every x86 CPU here uses. The CPUs themselves are in their own folders (`i8086/` and so on); [docs/x86.md](../../../../docs/x86.md)
says why they are split that way.

- `x86_common.h`: the FLAGS bits, the bus cycles as S2:S0 encode them, the parity table.
- `x86_disassembler.*`: one disassembler for all of them, from the 8086 to the 80486 and the V20's extra instructions, with
  the 8087's. `disassemble_x86(offset, read, model, code32)` reads through offsets of the code segment, so the caller
  adds the base. Vitrine's own, written from Intel's and NEC's manuals.
- `x86_trace.h`: trace lines, and the registers by name, for the debugger's services of any core with one of these CPUs. The
  Link's `instruction_start()` is where trace and execution hooks go.
- `core/`: the CPU behind the 80186 to 80486, with a [README](core/README.md) of its own.
- `tests/moo_reader.*`: reads the SingleStepTests suites' file format (MOO), for every CPU's tests.
- `tests/sst_808x.h`: runs those suites on the CPUs with the 8086's bus, clock by clock.
- `tests/sst_x86core.h`: runs them on X86Core's processors; `tests/flat_bench.h` and `tests/protected_bench.h` are those CPUs
  with nothing but memory, for the other tests.
- `tests/x86_disassembler_tests.cpp`: known encodings, and the length of every instruction in the suites.
