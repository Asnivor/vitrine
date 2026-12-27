<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HP Capricorn

Hewlett-Packard's own processor (1MB1) of the Series 80 desk-top computers: the HP-85, 83, 86 and 87.
`Capricorn<Link>` is a class template over the machine's bus, an instruction at a time.

- `capricorn.h`: the CPU. Its instructions, flags, cycle counts and interrupt sequence come from MAME's
  `src/devices/cpu/capricorn/capricorn.cpp` (BSD-3-Clause, F. Ulivi), which was written from HP's *HP-83/85 Assembler
  ROM* manual (00085-90444) and US patent 4,424,563.
- `capricorn_disassembler.*`: the Assembler ROM's mnemonics. Vitrine's own.

Sixty-four registers of eight bits, two pointers (ARP, DRP) that say which an instruction works on, multi-byte
instructions that run to a register boundary (pairs below R40, eights above), binary or BCD arithmetic with a nibble
(E) for the decimal shifts. A burst of bytes to a peripheral stays at one address: the peripheral's handler calls
`flatten_burst()`.

Not here: the HALT line of the I/O modules (a machine stops stepping instead), and the cycle-exact order of the bus
accesses within an instruction.

Tests: `tests/capricorn_tests.cpp` (`[capricorn]`). The HP-85's BASIC runs on it in that core's tests.
