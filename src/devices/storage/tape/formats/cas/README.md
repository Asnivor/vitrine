<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CAS

The Dragon's and the Tandy Color Computer's tape image: the bytes the BASIC ROM writes, with no timing. Each bit
is one cycle of a tone, least significant bit first: a 0 about 1200 Hz, a 1 about 2400 Hz.

**Vitrine's own code.** The cycle widths are **XRoar**'s (`tape_cas.c`: 813 and 435 samples of 16 at its 14.31818
MHz tick, measured off real tapes: 1102 Hz and 2052 Hz), and so is the waveform's phase (low for the first half of
each cycle, high for the second), which the ROM's bit reader depends on.

The tape is cut into blocks at the ROM's blocks (leader &55, sync &3C, type, length, data, checksum, trailing
&55; a block straight after another may have no leader at all), each described: a namefile block's name, type
and load address, a data block's length, the checksum's check. A short gap ends the tape.

**Leaders made up.** A real tape has a long leader wherever CSAVE started the motor; CAS files often keep only a
few bytes of it, and the loading ROM's motor delay (about half a second) then passes the leader by before its sync
has the 96 leader bits it needs (`?IO ERROR`). Before a namefile block, the block after it, and the first block
after an end-of-file block (a loader's next file), the leader is made up to 256 bytes of &55. XRoar handles the same
CAS files by skipping the ROM's delay when it sees a short leader; padding the tape keeps the ROM untouched.

Tests: `storage/tape/tests/cas_tests.cpp`.
