<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Mitsubishi 740 family

`m740.h` is the processor: an NMOS 6502 with the family's own instructions (SEB, CLB, BBS, BBC, LDM, COM, TST, RRF,
WIT, STP, the special-page JSR) and the T flag, under which ORA, AND, EOR, ADC, SBC, LDA and CMP work on the zero-page
byte at X. `m50740.h` is the microcontroller round it: M50740 (3 KB ROM) and M50741 (4 KB), with 96 bytes of RAM, four
ports, three timers and the INT1 request. `M50753` in the same file is the larger part: 192 bytes of RAM, 6 KB of ROM,
five ports (their registers and the timers' are at the same addresses), an 8-bit input port, an analogue-to-digital
converter and a pulse-width output.

Used by the Apple IIGS, whose keyboard, mouse and reset go through an M50741 (`cores/apple2gs`), and by the Macintosh
Portable and PowerBook 100, whose power manager is an M50753 (`devices/io/mac_pmu`).

**Ported from** MAME's `src/devices/cpu/m6502/m740.cpp`, `om740.lst` and `m5074x.cpp` (BSD-3-Clause, Olivier Galibert
and R. Belmont): the instructions, the order of their cycles and the register layout.

**Different from MAME:** the timers divide by (prescaler + 1) x (latch + 1), as the data book gives it. The converter
takes its 72 microseconds, where MAME's is ready at once.

**Left out:** timer X's three modes that use the CNTR pin, the CNTR interrupt's pin, and STP's stopped oscillator
(it waits like WIT, so the timers go on). The M50753's pulse-width output drives nothing.

**Tests:** `tests/m740_tests.cpp`.
