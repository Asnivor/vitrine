<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple block disk

A hard disk's image for the Apple II and IIGS: ProDOS's 512-byte blocks in order, bare (`.hdv`, `.po`) or in a 2MG file, whose
header can protect it. Vitrine's own code.

The image is held twice, as it is and as it was loaded, so that a state has only the blocks written since. `written()` gives
the file back, header included, once something has been written.

Used by the Apple IIGS's SmartPort disks and the Apple II's [hard disk card](../../../bus/apple2/block_card/README.md). The
Tests are in `tests/apple_block_disk_tests.cpp` (`[apple_block_disk]`), with the IIGS and card integration tests alongside.
