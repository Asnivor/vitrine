<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Denshi Mangajuku cartridges

`mangajuku_cartridge()` tells the two kinds of cartridge of Bandai's Design Master Denshi Mangajuku apart by their first
bytes. Both are plain dumps of 128K, four windows of 32K.

- A game's cartridge begins with the processor's vectors, of which it uses two: the start, and the timer's.
- A design cartridge has no program. It begins with a table of pictures, four bytes each: the window, a nought, and the
  address as the console sees it from 8000h on.

This comes from the nine dumped cartridges and the console's own program. What the rest of a design cartridge's table
means is not worked out here; the programs read it themselves.
