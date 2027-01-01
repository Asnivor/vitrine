<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# RT-11 (DEC PDP-11 and the Soviet machines like it)

RT-11's, DEC's system for the PDP-11, which the Soviet PDP-11s run under that name and as FODOS, RAFOS and TMOS:
blocks of 512 bytes, a home block (block 1) that says where the directory is, and a directory of segments of two
blocks each. A file is one run of blocks, and the directory has the runs in the disk's order, the free ones too. From
DEC's "RT-11 Volume and File Formats Manual".

Files can be read, but not changed. The disk can be checked for damage (`media/check`). Tests: `rt11_damage_tests.cpp`
in `tests/unit/media`.
