<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Fujitsu MBM29DL400TC

`Mbm29dl400` is the flash of 512K in the WonderWitch, the WonderSwan's cartridge for writing programs: programming a byte or a word,
erasing one of its fourteen sectors or all of it, the quick way of programming, and the maker's and the chip's numbers.

After ares @ 620acad1fa `ares/ws/cartridge/flash.cpp` (ISC) and the data sheet.

## Open

- Programming and erasing are done at once. The chip takes microseconds and up to a second, and tells how far it is meanwhile.
