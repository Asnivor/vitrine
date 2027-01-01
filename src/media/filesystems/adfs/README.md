<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ADFS and FileCore (Acorn's Electron, BBC Master and Archimedes)

Acorn's Advanced Disc Filing System, and RISC OS's FileCore after it: the Electron's, BBC Master's and Archimedes's
disks with folders. From Acorn's ADFS User Guide and the RISC OS 3 Programmer's Reference Manual, volume 2, chapter
"FileCore", with volume 5a for the large directories of RISC OS 4.

Files can be read, added, renamed and deleted, and folders made. The disk can be checked for damage (`media/check`).
Tests: `adfs_damage_tests.cpp`, `adfs_edit_tests.cpp`, `adfs_tests.cpp` in `tests/unit/media`.
