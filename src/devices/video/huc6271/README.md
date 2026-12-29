<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# HuC6271 "Rainbow"

Hudson's chip of the PC-FX that unpacks pictures while they are shown. A picture is 256 dots wide and comes in blocks of 16 lines, each either
packed like a JPEG (Y, U and V, with Huffman codes of the chip's own and the block's own quantisation) or as runs of palette colours with 4, 5, 6
or 7 bits for the length. One buffer is filled while the other is on the screen.

Ported from MAME @ db241df3f0 `src/devices/video/huc6271.cpp` (Angelo Salese, BSD-3-Clause).

The HuC6272 owns the memory with the stream and calls `decode_block()`. `tests/roms/pcfx/build.py` has a packer for both kinds, written from the
same tables, whose picture the test ROM shows.

Not modelled: smoothing of the colours between two dots, and the register that moves the picture against the sync. Tests: `[huc6271]`.
