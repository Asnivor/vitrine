<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Mitsubishi 740 family

`m740.h` is the processor: an NMOS 6502 with the family's own instructions (SEB, CLB, BBS, BBC, LDM, COM, TST, RRF,
WIT, STP, the special-page JSR) and the T flag, under which ORA, AND, EOR, ADC, SBC, LDA and CMP work on the zero-page
byte at X. `m50740.h` is the microcontroller round it: M50740 (3 KB ROM) and M50741 (4 KB), with 96 bytes of RAM, four
ports, three timers and the INT1 request.

Used by the Apple IIGS, whose keyboard, mouse and reset go through one (`cores/apple2gs`).

**Ported from** MAME's `src/devices/cpu/m6502/m740.cpp`, `om740.lst` and `m5074x.cpp` (BSD-3-Clause, Olivier Galibert
and R. Belmont): the instructions, the order of their cycles and the register layout.

**Different from MAME:** the timers divide by (prescaler + 1) x (latch + 1), as the data book gives it.

**Left out:** timer X's three modes that use the CNTR pin, the CNTR interrupt's pin, and STP's stopped oscillator
(it waits like WIT, so the timers go on).

**Tests:** `tests/m740_tests.cpp`.
