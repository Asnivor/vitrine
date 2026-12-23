# Vector-06C tapes

`vector_tape.h` makes the signal of the Vector-06C's two kinds of cassette recording from the files that are kept of
them:

- **a program for the boot ROM** (`.rom` at &0100, `.r0m` at 0, `.vec`): 256-byte blocks, each with a header (a name of
  25 characters, the first page, the number of blocks and how many are left, a checksum) and eight checked lines of 32
  bytes;
- **a BASIC 2.5 program** (`.cas`, the recording's bytes after the first &E6; `.bas`, the program alone).

A byte is eight bits, the highest first, and a bit two halves of opposite levels. A half lasts 227 us in a boot tape
and 365 us in BASIC's.

Written for Vitrine from the format's descriptions by Improver (`Formats.txt` and the BOOT26 boot ROM's comments,
<https://github.com/ImproverX>, GPL-3.0). The boot tape was checked against ivagor's recording of "Undefined 2023",
which it reproduces byte for byte. Tests: `tests/vector_tape_tests.cpp`, `[vector_tape]`.
