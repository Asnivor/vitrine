<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# 45GS02

The MEGA65's processor: the Commodore 65's 4510 with 28-bit addresses and three prefixes. `m45gs02.h` runs one instruction a `step()` and makes every bus cycle through a link supplied by the machine (a template parameter, so no virtual calls). The listing comes from the 4510's disassembler, which shows the prefixes as the instructions they are.

**Origin**: our own. It starts from [the 4510](../csg4510/README.md) of this tree and adds what the MEGA65 Book describes in its appendices "45GS02 Microprocessor" and "45GS02 & 6502 Instruction Sets" (GNU FDL 1.3 or later). Xemu's `cpu65.c` (GPL-2.0-or-later) was read for which opcodes take which prefix; no code is taken from it.

What it adds to the 4510:

- MAP with X = $0F sets the megabyte of the lower half's offset from A, and with Z = $0F the upper half's from Y;
- NEG NEG before an instruction: the 32 bits of A, X, Y and Z as one register, Q (LDQ, STQ, ADCQ, SBCQ, CPQ, ANDQ, ORQ, EORQ, BITQ, the shifts, INQ, DEQ, NEGQ);
- NOP before an instruction with a `(bp),Z` operand: a pointer of four bytes, to anywhere in the 28 bits;
- both: Q at such an address. With Q, Z isn't added to a pointer, except by LDQ;
- an RMW instruction on $D019 writes the old value first, so that `INC $D019` clears the VIC's interrupt as on a C64;
- program bytes and data go through different calls of the link, because data costs a cycle more at 40 MHz.

Known gaps:

- The cycle counts are the 4510's. The real chip's at 40 MHz differ by a cycle here and there (the Book's tables); the machine adds the one for each read of data, which is the common case.
- The 6502's undocumented opcodes, which the real chip has at 1 MHz as an option, don't exist.
- The hypervisor's mode is the machine's business, not this file's.

Tests: `tests/m45gs02_tests.cpp`. Used by [the MEGA65](../../../../docs/mega65.md).
