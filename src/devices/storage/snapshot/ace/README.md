<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Jupiter Ace snapshots (.ace)

The memory from 2000h to 7FFFh, packed by repeats: ED 00 ends it, ED, a count and a byte repeat the byte. Some programs
wrote the registers at 2080h and from 2100h to 2140h; programs that did not know of this leave rubbish there, so the
registers are used only when the memory size at 2080h looks right.

From MAME @ `db241df3f0` `src/mame/cantab/jupace.cpp` (BSD-3-Clause).
