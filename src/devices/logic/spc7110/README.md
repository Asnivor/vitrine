<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SPC7110

Epson's chip in three of Hudson's cartridges for the Super Nintendo: Far East of Eden Zero, Super Power League 4 and Momotaro Dentetsu Happy.

## Where it comes from

ares' `ares/sfc/coprocessor/spc7110` (ISC), commit 620acad1fa; the unpacking was found out by neviksti and written shorter by talarubi. Rewritten.

## The model

- Two ROMs: 1M for the program, up to 8M for the data in four blocks.
- Characters of one, two or four planes, unpacked eight dots at a time as they are read, from an entry in a table, with a skip at the beginning.
- The data's port with its step and its adjustment; products and quotients, which take 30 and 40 clocks.

Tests: `[spc7110]`.
