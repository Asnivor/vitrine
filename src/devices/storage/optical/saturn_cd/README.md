<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Saturn's CD block

A CD drive of double speed with a computer of its own: it reads ahead into 200 blocks, sorts the sectors by 24 filters into 24 heaps, and knows
the directories of the disc. `SaturnCd` has its commands as the console sees them through four words and a data port. It works from a
`devices::optical::CdImage` and gives the CD's music as samples.

Ported from Ymir @ d82da4045e `hw/cdblock/cdblock.cpp` (GPL-3.0-only). The program of the block's own SH-1 isn't run and isn't needed.
How long the drive takes to another place on the disc is Mednafen's (beetle-saturn-libretro @ 863e8760cc `mednafen/ss/cdb.c`, GPL-2.0-or-later).
So is how long it takes to reset its selectors, and that it still answers where the drive's sectors go meanwhile,
that the drive pauses while there is no room and seeks when there is some again,
and that its status stops saying "data" a moment after a seek begins and says it again with the first sector.

Not modelled: the MPEG card's commands (Video CD), and the ring at a disc's edge that says whether
it is genuine; every disc passes. `[saturn_cd]` tests it.
