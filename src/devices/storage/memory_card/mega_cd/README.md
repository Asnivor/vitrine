<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Mega-CD's backup RAM

The console keeps saved games in 8K of its own, and Sega's Backup RAM cartridge has 128K. Files of both (`.brm`, `.srm`) are the memory as it is.
The console and the media tool read and write them with these functions.

A memory is blocks of 64 bytes. The last one has the marks of a formatted memory, and four times over how many blocks are free and how many saves
there are. The directory goes down from there, two entries of 16 bytes to a block: the name (11 letters), whether the save is guarded, its first block
and its length in blocks. The saves lie one after another from block 1, without gaps.

The blocks of the directory, and of saves that ask for it, are guarded: 32 bytes with their sum, spread over 64 with two Reed-Solomon codes that put
errors right. Everything is written anew when a save is added, deleted or renamed.

Derived from Ian Karlsson's `buram` (MIT).
