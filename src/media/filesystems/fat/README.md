<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# FAT (MS-DOS, MSX, Atari ST, PC-98 and others)

The FAT filing system, 12, 16 and 32 bits: MS-DOS, the MSX, the Atari ST, the PC-98 and the rest. From Microsoft's
"FAT: General Overview of On-Disk Format" (1.03).

Files can be read, added, renamed and deleted, and folders made. The disk can be checked for damage (`media/check`).
Tests: `fat_damage_tests.cpp` in `tests/unit/media`.
