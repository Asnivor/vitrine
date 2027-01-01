<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The TI-99/4A's Disk Manager

TI-99/4A Disk Manager: 256-byte sectors numbered from zero. Sector zero holds the disk name and geometry; sector one
has sector pointers to descriptors, in the order of the files' names: the disk controller's program finds a file by
halving. A descriptor lists name, flags and three-byte clusters.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`ti99_dos_damage_tests.cpp`, `ti99_dos_edit_tests.cpp` in `tests/unit/media`.
