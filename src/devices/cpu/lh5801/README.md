<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sharp LH5801

Sharp's 8-bit CMOS processor of 1981, the heart of the PC-1500. `Lh5801<Link>` (header only) is ported from MAME's
`lh5801.cpp` and `5801tbl.hxx` (BSD-3-Clause, Peter Trauner), with these of our own:

- **The timer**, which MAME leaves out: a 9-bit polynomial counter that takes a step every 64 machine cycles (the
  crystal / 128) and asks for its interrupt (the vector at FFFA) when it reaches 1FF. The sequence is the table in
  Sharp's technical reference manual: the new low bit is bit 8 exclusive-or bit 3, and 000 stays 000. `AM0` and
  `AM1` load it; `CDV` clears the divider before it.
- **HLT** stops the processor until an interrupt is asked for, taken or not.
- **OFF** clears the BF flip-flop, which the machine reads as its power (`bf()`, `set_bf()`).
- **ADR** (A added to a register pair) leaves the carry of the whole pair, not of its low half (MAME leaves the low
  half's). The CE-150's ROM adds every byte read from a tape to its checksum with ADR and takes a carry afterwards as a
  read error, so with the low half's carry no tape longer than a few bytes loads.
- `FD 6D` tests the byte at U, as its neighbours `FD 4D` and `FD 5D` test those at X and Y (MAME has X there).

The registers: A, the pairs X, Y and U, the stack pointer S, the program counter P, and the flags T (carry, interrupt
enable, zero, overflow, half carry). Words in memory are high byte first. There are two address spaces of 64K: ME0,
the memory, and ME1, which the instructions after the prefix `FD` reach. One-byte calls (`C0` to `FE`, even) go
through a table of addresses at FF00. `ITA` reads the eight input pins, which on the PC-1500 are the keys' rows.

The cycle counts are MAME's, in machine cycles of two crystal periods.

`lh5801_disassembler.h/.cpp` disassembles the instructions implemented here, including the `FD` second-page
forms, using Sharp's mnemonics.

Used by: `pc1500`. Tests: `tests/lh5801_tests.cpp`, tag `[lh5801]`.
