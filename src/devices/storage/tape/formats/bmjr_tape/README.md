<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hitachi Basic Master cassettes (.bin) and S-records (.s)

A `.bin` file holds the bytes of a cassette of the Basic Master Jr (MB-6885) or its Level 2 predecessors as the monitor
ROM writes them. A file is records of up to 256 bytes; each is

- a leader of 65 bytes of FFh (the ROM looks for five) and a 01h;
- a header of 14 bytes: 0 in the last record, else 1; 1; six letters of name, a full stop and `B` (machine code) or `S`
  (BASIC); the record's number; its length, 0 for 256; its address, the high byte first. Then the negated sum of these;
- the bytes and their negated sum.

`read_bmjr_tape()` plays each record as the machine records it, at 300 baud: a zero, the bits from the lowest and two
ones, a one eight waves of 2400 Hz and a zero four of 1200 Hz.

A `.s` file is a program as Motorola's S-records. `bmjr_tape_of()` makes the tape that the monitor's P (punch) command
would write of it.

## Where it comes from

Written for Vitrine from the monitor ROM's own routines, by running them: F5D6h writes a record and F71Fh loads one. The
files checked are Inufuto's games from the TOSEC's collection; their last record has no byte of data.

## Tests

`tests/bmjr_tape_tests.cpp`. That the machine's ROM reads the tape is tested with the core
(`src/cores/basicmaster/tests/`).
