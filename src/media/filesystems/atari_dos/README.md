<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari DOS 2 and 2.5, MyDOS

Atari DOS 2, 2.5 and MyDOS, on an Atari 8-bit's disk: a directory of eight sectors from 361, and files whose every
sector ends with the number of the next. From the Atari DOS 2.0S source listing in Inside Atari DOS (Wilkinson) and
MyDOS's own manual for its folders.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`atari_dos_damage_tests.cpp` in `tests/unit/media`.
