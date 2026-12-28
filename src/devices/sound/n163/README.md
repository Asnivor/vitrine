<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Namco 163, the sound

`N163`: one to eight voices that read waves of four bits out of 128 bytes of RAM, which their registers share, in Namco's cartridge chip for the
Famicom (Megami Tensei II, Rolling Thunder, King of Kings). Written from the description on nesdev.org.

The chip puts one voice out after the other, one for fifteen cycles, so that with eight of them the turns themselves are at 15 kHz. `level()` gives their
mean instead: the whistle of the real cartridges isn't there. How much louder than the console the chip is differs from board to board, and the board
(`src/cores/nes`) sets it. `tests/` has `[n163]`.
