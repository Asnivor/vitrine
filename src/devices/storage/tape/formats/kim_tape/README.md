<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# KIM-1 tape files

`.kim` and `.kim1`: an address, a length, a file number and the bytes behind the letters "KIM1". Played as the KIM-1's
monitor records them: a hundred synchronisation characters, `*`, the number, the address and the bytes as hexadecimal digits,
`/`, a checksum and two ends of tape; each bit nine waves of 3623 Hz, a part that is high for a 0 and low for a 1, and six
waves of 2415 Hz.

Vitrine's own. The signal is that of the KIM-1 *User Manual*, appendix E, and its listing; the file is laid out as MAME's
`src/lib/formats/kim1_cas.cpp` (BSD-3-Clause, Wilbert Pol) reads it. No code was taken.

Tests: `tests/kim_tape_tests.cpp` (`[kim_tape]`), and the KIM-1's own.
