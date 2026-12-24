<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# National JR-100 programs (.prg)

`PROG`, then little-endian 32-bit words: the version (1), the name's length, the name, the address, the length, and 0 for
BASIC or anything else for machine code; the bytes follow. A later version 2, cut into sections, is not read.

`jr100_tape_blocks()` plays a program as the machine's SAVE (BASIC) or MSAVE (machine code) records it:

- 4080 ones, a header of 32 bytes and its sum: 16 bytes of name, the address and the length (high byte first), the type
  (00h BASIC, 4Dh machine code) and 11 zeros;
- 255 ones, the program and its sum, 255 ones.

A byte is a zero, its bits from the lowest and two ones. A one is four waves of 2355 Hz and a zero two of 1178 Hz: the
6522's shift register sends AAh or 66h, a half wave of a one every 190 cycles of the 894,886 Hz clock (589 baud).

## Where it comes from

Written for Vitrine. The file's layout follows MAME's quickload (`src/mame/matsushita/jr100.cpp`, BSD-3-Clause, read
for facts). The tape's is Enri's ("JR-100 VIA", cmpslv3.stars.ne.jp), checked against what the ROM's SAVE sends to the
shift register and against the ROM's loader, which takes the header and the program as written here.

## Tests

`tests/jr100_prg_tests.cpp`. That the machine's ROM reads the tape is tested with the core (`src/cores/jr100/tests/`).
