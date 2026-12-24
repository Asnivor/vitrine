<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# National JR-200 tapes (.cjr)

The bytes of a cassette's blocks, without the leaders between them:

- **a block**: 02h, 2Ah, its number, its size (00h is 256), its address, its data, and the sum of all these;
- **a header**, the first block: 16 characters of name, the type (00h BASIC, 01h machine code), the speed of the rest
  (00h 2400 baud, else 600), eight bytes of FFh;
- **the end**: 02h, 2Ah, FFh, FFh and the address behind the last byte, without a sum.

Several files may follow each other. The later parts of some games have no header: only the game's own loader reads them.
A game kept as several `.cjr` files is one tape when they are joined in their order.

`read_cjr()` plays them: a header at 600 baud, as the ROM always has it, and the rest at the header's speed. A byte is a
one, its eight bits inverted from the lowest, and three zeros; at 2400 baud a one is a wave of 2400 Hz and a zero half a
wave of 1200 Hz, and at 600 baud four times as many. Leaders are zeros: 2.2 seconds before the first file and 4 before
the others, 53 ms before a block and 27 behind it. `cjr_files()` puts every file together.

## Where it comes from

Written for Vitrine from what the JR-200's ROM writes and reads, Enri's notes on the machine (cmpslv3.stars.ne.jp) and
the `.cjr` files in TOSEC.

## Tests

`tests/cjr_tests.cpp`. That the machine's ROM reads the tape is tested with the core (`src/cores/jr200/tests/`).
