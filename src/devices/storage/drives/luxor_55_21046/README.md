# Luxor 55 21046 disk controller

The disk units of the Luxor ABC 80 and ABC 800 family: ABC 830 (160K a disk), ABC 832 (640K) and ABC 838 (8-inch, 1M).
One card drives them all, told apart by its switches. It has a 4 MHz Z80A, 8K of ROM, 8K of RAM, a Z80 DMA and an
FD1793, and talks to the computer over the ABC bus: the machine selects card 44, 45 or 46, then passes command and data
bytes while watching the card's busy bit.

The card's real firmware runs here (`diab 207.6cd`, version 2.07). The FD1793, the DMA and the drives are Vitrine's
shared ones. The memory and port maps, the latches and the switches are from MAME's `lux21046.cpp` (BSD-3-Clause, Curt
Coder).

The drive's ready line polarity, the FDC9229's precompensation and the card's 2K RAM link are not modelled. Nor is the
ABC 1600's end of the card.
