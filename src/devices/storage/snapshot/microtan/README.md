<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Microtan 65 snapshots (.m65, .dmp, .hex)

A `.dmp` has the first 8K, a bit for each character cell that shows blocks, and the registers; an `.m65` has the chips'
state too. A `.hex`, in Intel's form or the Zillion emulator's, is read as a `.dmp` with zeros where it says nothing.

From MAME @ `db241df3f0` `src/mame/tangerine/microtan_m.cpp` (GPL-2.0-or-later).
