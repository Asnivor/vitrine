<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Robotron A 5105 tapes

RBASIC's cassette routines are the MSX's in all but their addresses: 1200 baud, a zero one wave of 1200 Hz and a one two
of 2400 Hz, a start bit and two stop bits, and a first block of ten type marks (`D3` CSAVE, `D0` BSAVE, `EA` text) and
six letters of a name. So `../msx_cas/` reads and signals them.

What is added here is the program file: a `.BAS` that SAVE wrote to a disk (`FF`, then the tokenised lines, linked from
&8001 on) becomes the recording that CSAVE would make of it. A file copied off a CP/M disk is longer than its program;
the lines' links say where it ends.

Read off the ROM's listing (see `docs/a5105.md`); no code was ported. Tests: `[a5105_tape]`.
