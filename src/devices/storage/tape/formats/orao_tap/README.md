<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Orao tapes (.tap)

The bytes of a PEL Orao's cassette, behind 360 bytes that list its files:

- 68h 01h: where the first file starts, 360;
- 18 bytes for each file: a zero, ten characters of name, `O` for memory or `B` for BASIC, the address (for BASIC the
  number of its pieces), the length less one, and where the next file starts, or 0.

A file is what the machine sends: 256 bytes of FFh, 7Fh, a heading, and then the memory behind another 256 bytes of FFh and
7Fh. BASIC comes in pieces of 256 bytes, each with a heading of its own.

Other files have no list: they are the tape's bits as they were heard, the highest of a byte first, from 4Fh and the leader
on. Nothing in them starts at a byte, so the files are found by their headings: a leader, a zero, four times 1Bh, the type,
the name, a piece's number, the address and the length less one.

`orao_tape_blocks()` sends the bits from the lowest. A bit is one wave: two halves of 204 µs for a zero and of 385 µs for a
one. The ROM (EE1Ch) counts the time of both halves.

## Where it comes from

Written for Vitrine. The list was made out from the files that are around, and the headings from what the ROM reads
(F5F1h). The lengths of the waves are those of MAME's `src/lib/formats/orao_cas.cpp` (BSD-3-Clause, read for facts), which
also says in what order the bits of the files without a list are.

## Tests

`tests/orao_tap_tests.cpp`. That the ROM reads the tape is tested with the core (`src/cores/orao/tests/`).
