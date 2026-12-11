<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC6809E

Motorola's 6809E, `M6809<Link>`: the CPU of the Dragon 32 and 64 (`cores/dragon`) and of the Tandy Color
Computer.

## Origin

Ported from **XRoar** by Ciaran Anscomb (`src/mc6809/mc6809.c`, `mc6809_common.c`, `src/mc680x/mc680x_ops.c`;
GPL-3.0-or-later; www.6809.org.uk/xroar, the repository at commit 0b5fe36a, 2026-12-07). XRoar is the most
accurate Dragon emulator, and its 6809 carries the results of years of measurement:
- every bus cycle of every instruction, with the dead ("VMA-invalid") cycles that read &FFFF, after the
  "MC6809 Cycle-By-Cycle Performance" tables, so a machine that times each cycle (the Dragon's SAM, with its
  slow RAM and fast ROM cycles) sees what the chip does;
- the interrupt latches sampled on every cycle, the NMI armed only once S is loaded, SYNC, CWAI and HALT;
- the undocumented opcodes, from Ciaran Anscomb's "Illegal Op-codes" (Dragon Update, 1994), David Banks's
  (hoglet67) and David Flamand's undocumented-behaviour studies: page 2/3 prefixes falling through to the
  unprefixed instruction, chained prefixes, the NEG/LSR/DEC/CLR duplicates (the illegal DEC sets C, the illegal
  CLR leaves it), NGC, the immediate STX/STU, &87/&C7, the slow ANDCC (&38), the CC shift (&18), RESET (&3E),
  &103E/&113E, XADDD/XADDU, &108D/&118D as LBRA and the HCF lock-ups (&14, &15, &CD).

Changed from the original: a class template over the machine's bus (called directly, no delegates), the opcode
dispatch regrouped by register and page rather than XRoar's case lists (the same decode: every page/opcode pair
goes where XRoar's sends it), savestates in Vitrine's archive. XRoar's trace buffer is not kept: the
disassembler reads memory instead.

- `m6809.h`: the CPU. `step()` runs one pass of the data sheet's flow chart (an instruction, an interrupt's
  entry, or one cycle of waiting).
- `m6809_disassembler.*`: Vitrine's own, decoding as the CPU does (the undocumented opcodes marked `*`).

## Tests

`tests/m6809_tests.cpp`:
- **Martin Åkesson's MC6809 integration suite** (mc6809-core, github.com/c0rner/mc6809-core, Apache-2.0;
  `tests/mc6809-core/` holds its source and binary, the licence in `licenses/mc6809-core-Apache-2.0.txt`): 25
  routines covering every addressing mode, the ALU's flags, the stacks, SWI/SWI2/SWI3, IRQ, FIRQ and NMI.
  **Passes.**
- the data sheet's cycle counts for 52 instructions and addressing modes (and RTS, RTI with E clear and set);
- IRQ and FIRQ stacking and vectoring, SYNC waking on a masked line;
- the undocumented opcodes: a page-2 prefix falling through, XDEC, XCLR, NGC both ways, &38's extra cycle, the
  immediate STX, HCF;
- the disassembler.
