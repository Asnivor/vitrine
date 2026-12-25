<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# TK2000 tapes (.ct2)

What a TK2000 or MPF-II sends to its recorder. `CTK2`, and then chunks, each of two letters, a length of two bytes (the lowest
first) and that many bytes:

- `CA`, empty: a file's long leader;
- `CB`, empty: what is before each piece;
- `DA`: a piece's bytes.

A piece starts with the file's name (six characters with bit 7 set), the number of its last piece and its own number, and ends with a
sum: the exclusive OR of all its bytes is FFh. Piece 0 is the heading, with the address of the first byte and of the last. The others
have 256 bytes each.

`ct2_tape_blocks()` makes the signal: one wave a bit, the highest bit first, with these half waves:

| What | Half waves | µs each |
|---|---|---|
| `CA` | 9472 | 492 |
| `CB` | 64, then the two of the start | 667, then 200 and 246 |
| a zero | 2 | 246 |
| a one | 2 | 492 |

`ct2_files()` lists the files.

## Where it comes from

Written for Vitrine: the container was made out from the files that are around, the pieces from what the ROM reads (EDC3h), and the
half waves were measured on a tape that the ROM wrote (`SAVET`).

## Tests

`tests/ct2_tape_tests.cpp`. That the ROM reads the tape is tested with the core (`src/cores/mpf2/tests/`).
