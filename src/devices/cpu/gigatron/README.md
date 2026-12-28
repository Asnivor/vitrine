<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Gigatron TTL processor

The processor of the Gigatron kit: no microprocessor but 7400-series chips. `GigatronCpu` (header only) has the
accumulator, X, Y, the output register and the program counter; the machine gives it the ROM and the RAM.

- An instruction is a byte: three bits of operation (load, and, or, exclusive or, add, subtract, store, branch), three
  of addressing mode, two that say what is on the bus (the operand, the RAM, the accumulator, the input register). Its
  operand is the ROM word's other byte.
- Every instruction takes one clock. The next instruction is fetched while this one runs, so the instruction after a
  jump is always carried out before the jump takes effect.
- Branches stay within their 256-word page and look at the accumulator (positive, negative, zero); a jump to anywhere
  takes its page from Y.
- A store from the RAM (which the hardware allows and leaves undefined) stores 0 here.
- The second output register (lamps and sound), which takes the accumulator when the picture's line sync rises, is the
  machine's, as it depends on what the output register is wired to.

After `gtemu.c` in the kit's repository (BSD-2-Clause, Marcel van Kervinck), which is the designers' own description of
the hardware in forty lines of C.

The Gigatron debugger disassembles each 16-bit instruction word from its operation, addressing mode and bus fields.

Tests: `tests/gigatron_tests.cpp`, tag `[gigatron_cpu]`.
