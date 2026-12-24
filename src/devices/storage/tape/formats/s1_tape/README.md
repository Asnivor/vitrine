<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hitachi S1 tapes (.l3b, .l3c)

Two text files, with line ends that mean nothing:

- **`.l3b`** has a character for each bit, 0 or 1, as the machine's ACIA gets them: a zero, eight bits from the lowest,
  a parity bit in some programs' own blocks, one or two ones. More than 30 zeros on end are a silence;
- **`.l3c`** has one for the signal's level at each of 4800 moments a second, 1 or H and 0 or L. A half wave of one
  moment is 2400 Hz, and one of two is 1200 Hz.

`read_s1_bits()` and `read_s1_levels()` play them. A one is 2400 Hz and a zero 1200 Hz, at 600 or 1200 baud.

The bits don't say how fast they are. The machine goes from 600 to 1200 baud with BASIC's `MOTOR ,1`, so a program on
the tape that has that statement speeds up what follows the next silence. The recording (WAV) of the one tape at hand
that does so changes there as well. A machine-code program that sets the speed itself isn't noticed.

## Where it comes from

Written for Vitrine from the files in TOSEC, held against the recordings of the same tapes there.

## Tests

`tests/s1_tape_tests.cpp`. That the machine's ROM reads the tapes is tested with the core (`src/cores/bml3/tests/`).
