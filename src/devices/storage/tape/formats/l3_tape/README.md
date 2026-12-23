<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hitachi Basic Master Level 3 tapes (.l3)

The bytes of a cassette as the machine writes them, its leaders included, with nothing added:

- **a record**: 90 bytes of FFh (10 between a program's records), 01h, 3Ch, the type (00h header, 01h data, FFh the
  end), the length, the data, the sum of all these from the type on, and three or four zeros;
- **a header's data**: eight characters of name, the kind (0 BASIC, 1 data, 2 machine code), 0000h for a program in the
  machine's own form or FFFFh for text, nine zeros;
- **machine code's data**: 00h, the size, the address, the bytes, then FFh, 0000h and the start.

`read_l3_tape()` plays them at the 600 baud the machine starts with: a zero, eight bits from the lowest, two ones; a one
is four waves of 2400 Hz and a zero two of 1200 Hz. `l3_tape_file()` reads the first header, and `l3_tape_files()` puts every file together.

## Where it comes from

Written for Vitrine from what the BASIC ROM writes and reads, Sasaji's notes on the machine and the `.l3` files in
TOSEC. The `.l3b` and `.l3c` files there keep the bits of an S1's tapes as characters, and are not read.

## Tests

`tests/l3_tape_tests.cpp`. That the machine's ROM reads the tape is tested with the core (`src/cores/bml3/tests/`).
