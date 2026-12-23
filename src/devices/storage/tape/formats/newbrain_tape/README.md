<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Grundy NewBrain cassettes (.bas and .dat)

The files that programs for the NewBrain are passed on in keep the bytes of its cassette: blocks of a zero, a word with
the length, the data, a byte of type and a word with the sum of all but the first zero, starting at &3B; nine zeros
follow. The type has bit 7 set for the block with the file's name, bit 6 for the last of the data, and the block's number
below. A program's text runs from its last byte to its first, a name
forwards. Files put end to end are read as one tape.

`read_newbrain_tape()` plays each block as the machine records it: a pilot of 8191 edges, two of 70 cycles of the COP420
(4 us each) and two of 138 in turn; a 1; and for every byte its bits, the highest first, a 0 and a 1. A 1 is four edges 52
cycles apart, a 0 two edges, 104 and 108 cycles.

## Where it comes from

Written for Vitrine. The layout of a block is z88dk's (`src/appmake/newbrain.c`, read for facts) and was checked against
files from the TOSEC's collection. The signal is what the COP420's own ROM writes for a `SAVE`, taken from its pin by
running both processors' ROMs together.

## Tests

`tests/newbrain_tape_tests.cpp`. That the machine's ROMs read it is tested with the core (`src/cores/newbrain/tests/`).
