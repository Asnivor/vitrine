<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC6801 family (MC6803 and HD6301) and MC6800

The Atari ST keyboard uses `M6801<Link, true>` for the Hitachi HD6301V1.
This variant adds AIM, OIM, EIM, TIM, XGDX and SLP, with MAME's
`m6801.cpp` cycles_63701 table. The original template default retains
MC6803 timing. The keyboard supplies the ROM and port wiring.

`M6800<Link>` is the plain **MC6800** (the APF M-1000's, `cores/apf`): the same instructions without the 6801's own,
with Motorola's data sheet for its cycles, `CPX` taking N and V from the high bytes and leaving C, bits 6 and 7 of the
condition codes always set, and nothing inside the chip, so all 64K are the machine's. `instruction_cycles()` tells a
machine when an access falls. The codes without an instruction do nothing for 2 cycles (9Dh and DDh stop a real one);
an instruction more runs after `CLI` or `TAP` lets interrupts in. TSC, DBE and HALT are not modelled.

`Hd6303x<Link>` is Hitachi's **HD6303X**, and the HD6301X0 with its ROM outside (the Psion Organisers', `cores/psion2`):
the HD6301's instructions, 192 bytes of RAM from &0040, a second output compare, the 8-bit timer with its interrupt and
output (which can clock the serial port), all eight pins of port 2, ports 5 and 6, and the RAM control register's
enables for IRQ1 and IRQ2. Not modelled: the trap for an illegal instruction, HALT, the memory-ready wait, port 7's
pins, the second timer's external clock and the synchronous and nine-bit serial modes.

`Mc6801u4<Link>` is Motorola's **MC6801U4** (the TV Boy's cartridges, `cores/ctvboy`): 192 bytes of RAM from &0040, a second and
a third output compare at &001A and &001C with their enables at &0018, the status register at &0019, and the counter again at &0015.
Not modelled, as in MAME: the second input capture, the compares' output pins, the first timer's enables in the second control register,
and the counter's external clock (&0017).

`Mb8861<Link>` is Fujitsu's **MB8861**, the MC6800 of the National JR-100 (`cores/jr100`), with six instructions more:
`NIM` (71h), `OIM` (72h) and `XIM` (75h) and, or and exclusive-or an immediate byte into an indexed one, `TMM` (7Bh)
tests one under a mask, and `ADX` (ECh, FCh) adds to X. The data sheet's table gives their operation and cycles but
not the flags of `TMM` and `ADX`: those here are the IBM 370's `TM`, and what the sum gives. The JR-100's own ROM uses
none of the six.

Motorola's MC6801 family as the **MC6803**, `M6801<Link>`: the CPU of the Tandy TRS-80 MC-10 and the Matra
Alice (`cores/mc10`). The MC6803 is an MC6801 without its internal ROM: the 6800 instruction set, the 6801's
extras, the 128-byte internal RAM and the I/O registers at &0000-&001F.

## Origin

Ported from **MAME** (BSD-3-Clause, copyright-holders Aaron Giles): `src/devices/cpu/m6800/m6800.h`,
`m6800.cpp`, `6800ops.hxx` (the instructions, flags and 6800 cycle table), `src/devices/cpu/m6800/m6801.h`,
`m6801.cpp` (the 6803's opcode and cycle tables, the free-running timer with input capture and output compare,
the four ports with data-direction registers, the serial communications interface) and `6800dasm.cpp` (the
disassembler's table and formats). See `licenses/MAME-m6800-BSD-3-Clause.txt`.

Changed: a C++ class template over the machine's bus (called directly, no virtual dispatch), instruction-stepped
(`step()` returns the cycles), the internal RAM/I/O map and side-effect-free peek in the CPU, timers advanced per
cycle rather than in batches, the serial port clocked by the CPU's cycles, savestates in Vitrine's archive, and a
standalone disassembler.

## What it does

- Every legal MC6800/MC6801 instruction (the 6803's table): the ALU flags as MAME computes them, DAA, MUL, the
  16-bit loads/stores/adds/subs, CPX, LSRD/ASLD, ABX, BSR/JSR direct, the immediate stores' 6800 quirk, and the
  illegal opcodes as 4-cycle no-ops.
- IRQ, NMI, SWI, WAI and the MC6801's IRQ2 sources in MAME's priority: IS3, input capture, output compare, timer
  overflow, serial.
- The 16-bit free-running counter (incremented every CPU cycle), output compare with P21 output (OLVL), timer
  overflow flag, input capture on the TIN pin's selected edge, counter/OCR writes.
- Ports 1-4 with DDR, the combined input/output pin levels, port 2's serial transmit on bit 4, P3CSR/OSS and
  handshake latch bits.
- The serial port's registers (RMCR, TRCSR, RDR, TDR), the internal clock divisors 16/128/1024/4096, the
  transmit/receive bit state machines at a coarse tick (as MAME models them), and the RAM control register.

What it doesn't do: the 6801's ROM/modes and expansion bus, the MC6801U4's extra compares, the HD63701's
own extras and the external serial clock. The receiver samples on the divider's tick, as MAME's does, unless the
machine asks for `kStartBitSync`: then it looks at the line eight times a bit, starts at a start bit's edge and takes
each bit in its middle, as the chip does. A machine whose sender isn't clocked by this processor needs that, or bytes
are lost whenever the two clocks happen to fall together.

## Tests

`tests/m6801_tests.cpp`: every opcode's cycle count against MAME's table, the instructions and ALU flags,
addressing modes and branches, subroutines and stacks, SYI/RTI/WAI/NMI/IRQ, internal RAM and ports, the timer
(compare, overflow, input capture, IRQ2 vectors), and the disassembler.

The MC6800's (`[m6800]`): the data sheet's cycles for every instruction, what the 6801's codes do on it, `CPX`, the
low addresses, `DAA` for every pair of digits, interrupts, `WAI` and the state. The MB8861's own instructions
(`[mb8861]`).

A Link with `static constexpr bool kExternalPage = true` answers &0020-&007F itself, as the Epson HX-20 needs, and
`disassemble_hd6301` knows the HD6301's own instructions.
