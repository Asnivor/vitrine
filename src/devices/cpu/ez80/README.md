<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Zilog eZ80

Zilog's Z80 of 1999 with 24-bit registers and addresses and a pipeline that runs most instructions in as many clocks as
they have bytes. `Ez80<Link>` (header only) is ported from Tom Morton's `ez80` crate (BSD-3-Clause, itself from Iván
Izaguirre's `iz80`), whose tests are checked against Zilog's manual UM0077 and an eZ80F92.

- **Two modes**: ADL mode has 24-bit registers and addresses, and Z80 mode 16-bit ones within the 64K page that MBASE
  names, each with its own stack pointer (SPL, SPS). The suffixes `.SIS`, `.LIS`, `.SIL` and `.LIL` (the opcodes of
  LD B,B, LD C,C, LD D,D and LD E,E) give one instruction the other size, and a call or jump with one changes the mode.
- **Illegal instructions trap** to address 0; the Z80's undocumented opcodes (SLL, `DD CB` with a register) are among
  them.
- **Time** is the machine's: every access costs what its link counts, and `idle()` gets the processor's own clocks. A
  repeating block instruction fetches its opcode once, so LDIR takes 2 + 3 for each byte.
- **Interrupts** come from the peripherals of the same chip, each with its own vector, so the machine picks one and
  calls `interrupt()`. As on a Z80, none is accepted straight after EI, which the crate doesn't model.
- LD I,HL and LD HL,I are left out (they trap): the eZ80F92 and its relatives have an 8-bit I.

`ez80_disassembler.h` is our own disassembler, for either mode.

Used by: `agon`. Tests: `tests/ez80_tests.cpp`, tag `[ez80]`: the manual's cases, and every instruction that the Z80
has too, compared with our Z80.
