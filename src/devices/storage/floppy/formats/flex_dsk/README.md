<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# FLEX disk images

Plain sectors of the disks of FLEX, the 6809's operating system, and of POLYSYS, which the Polycorp Poly's network
loads from its server; with them the Poly's CP/M disks.

- Origin: Vitrine's own. The sizes and the sectors' order are documented at the Poly Preservation Project.
- 8-inch disks of 15 sectors a side and 5.25-inch ones of 10, in FM; 5.25-inch ones of 18 a side, in MFM.
  Track 0 of those is in FM with 10 a side, as FLEX's own driver has it ("track 0 is always single density"); the image
  has room for 18 there, and its spare sectors stay empty.
- A 6800's boot sector (it loads the stack pointer and branches) is numbered 0 on the disk, as SWTBUG wants it; the
  sector after it is 2. MAME tells such a disk the same way.
- Tests: `tests/flex_dsk_tests.cpp` and `../../tests/flex_dsk_tests.cpp` (`[flexdsk]`).
