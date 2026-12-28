<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Powertran Cortex disk images

The `.dsk` files of the Cortex emulator WinCortex: a disk's sectors, then 16 bytes that begin "CORTEX DISK" and give its
tracks, sides and density.

- Origin: Vitrine's own, from the notes that come with the images and the disk commands in the Cortex's ROM, whose source
  was published at powertrancortex.com.
- 16 sectors a track, 1 to 16: 128 bytes in FM, or 256 in MFM with three A1 marks and no byte after them.
- That a cylinder's two sides follow one another is taken from what CDOS reads.
- Tests: `tests/cortex_dsk_tests.cpp` and `../../tests/cortex_dsk_tests.cpp` (`[cortexdsk]`).
