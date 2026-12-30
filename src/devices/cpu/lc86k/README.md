<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sanyo LC86000

`Lc86k<Machine>` in lc86k.h is the processor of Sanyo's LC86000 and LC86100 series: an accumulator, B and C, a pointer to tables, two banks of 256 bytes
of RAM, and registers in the same space as the RAM. The Machine has the program, the registers of the chip and the requests; the comment above the class
lists its functions.

| File | What is in it |
|---|---|
| `lc86k.h` | the registers, the instructions, the interrupts |
| `lc86k_disassembler.h`, `.cpp` | the listing, in the words of `tools/testrom/cpu_lc86k.py` |

The code is ours. When an instruction looks at a register, when an interrupt gets in, and the flags of `MUL` and `DIV` follow libevmu @ d6f31e4ebc
`lib/source/hw/evmu_cpu.c`, `evmu_isa.c`, `evmu_pic.c` (MIT, Copyright (c) 2023 Falco Girgis), whose author measured them on Visual Memories. What the
instructions do was compared with Marcus Comstedt's description of the chip and with MAME @ db241df3f0 `src/devices/cpu/lc8670/lc8670.cpp`.
