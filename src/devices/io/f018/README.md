<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CSG F018 "DMAgic"

The Commodore 65's DMA controller. The processor writes the address of a list of commands; the controller takes the bus, reads the list and copies, fills, swaps or mixes memory, one access a cycle, giving way to the video chip.

**Origin**: our own, from Commodore's "C64DX System Specification" (1991), section 2.7, for the first version. The specification says that a later one's bits differ. That version (the F018B, a command of twelve bytes) follows the lists that the later C65 ROMs build and the published notes of Xemu's author, whose emulator was read as a reference; no code is taken from it.

The machine chooses the revision, because a ROM works with one of the two only.

Not known, so chosen here:

- a transfer's addresses stay in their 64K, and a count of zero is 64K (or 256 for a row or the rows of a modulo);
- the minterms of the F018B are the top four bits of its second command byte;
- an interrupted command goes on when the status register is read, as the specification says, from the byte it was at.

Tests: `tests/f018_tests.cpp`. Used by [the C65](../../../../docs/c65.md).
