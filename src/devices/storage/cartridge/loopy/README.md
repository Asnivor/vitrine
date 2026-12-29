<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Loopy cartridges

What a cartridge of Casio's Loopy says about itself. Its ROM begins with seven long words, the highest byte first: where
the program begins (0E000080h) and the ROM ends, a sum, a word of ones, and where the battery's memory begins (02000000h)
and ends.

- `is_loopy_cartridge()` knows a file by the first and the fifth of them.
- `loopy_in_order()` puts an image in the console's order. MAME's images have the two bytes of each word changed over,
  No-Intro's haven't. Magical Shop has no header; there the words 000Bh (`rts`) are counted in both orders.
- `loopy_save_size()` is the battery's memory: 8K in most, 32K in two of those looked at.

The meaning of the words comes from the eleven dumped cartridges, and from what Gloopy @ a87f853d21 says of them.
