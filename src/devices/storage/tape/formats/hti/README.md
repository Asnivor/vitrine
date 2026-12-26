<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HTI tape images

MAME's image of an HP DC100 tape cartridge, as the HP-85 uses it: two tracks of 16-bit words, each with its place on
the tape, the bits as long and short stretches between flux reversals. `HtiTape` reads and writes the file and keeps
the words, each track in one block of memory sized for a whole tape so that writing allocates nothing; the tape unit (`../../hp1ma6/`) reads and writes them a bit at a time.

Ported from MAME's `src/lib/formats/hti_tape.cpp` (BSD-3-Clause, F. Ulivi): the file's layout, the bits' lengths, the
holes' places and the rule for writing a word over others. The older "TACO" files are read as well.

Not here: the HP 9825's 17-bit words and the HP 9845's Manchester tracks ("HTI1"), which no machine of Vitrine's uses.

Tests: `tests/hti_tape_tests.cpp` (`[hti]`).
