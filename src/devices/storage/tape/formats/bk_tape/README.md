<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Elektronika BK cassettes and .bin files

A `.bin` is a program as the BK's monitor has it in memory: a word with its address, a word with its length and the
bytes. `bk_tape_blocks()` turns one into the signal the BK-0010's monitor writes, so that every loader reads it.

## Where it comes from

Written for Vitrine. The signal is described in L. Radchenko's book of 1990 on the BK and its cassette recorder: whole
waves whose lengths are 1, 2, 4 and 8 units, a synchronising wave after every bit, tuning runs of short waves between
markers, a header of the address, the length and sixteen characters of name, the data, and their sum with its carries
added back. The lengths of the half waves are those that the monitor's own routine at 116076 makes at 3 MHz, taken by
running it.

## Tests

`tests/bk_tape_tests.cpp`: the signal is taken apart again by the length of its waves. That the machine's ROM reads it is
tested with the core (`src/cores/bk/tests/`).
