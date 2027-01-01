<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# OS-9 and NitrOS-9 (RBF disks)

Microware's OS-9 for the 6809 (and NitrOS-9 after it) on the Dragon, the Color Computer and others: its Random Block
File manager's disks. Sectors of 256 bytes, counted from the disk's start; every number has its high byte first.
Sector 0 describes the disk: its sectors (3 bytes), the bytes of the map (at 4), the sectors to a bit of it (6), the
top directory's descriptor (8), and its name (1Fh), whose last letter has its top bit set. From sector 1 on is the
map, with a bit set for what is taken, the highest bit first. The layout of an entry is at the head of `os9_rbf.cpp`.

Files can be read, added, renamed and deleted, and folders made. The disk can be checked for damage (`media/check`).
Tests: `os9_rbf_damage_tests.cpp` in `tests/unit/media`.
