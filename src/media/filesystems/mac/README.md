<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MFS and HFS (Macintosh)

The Macintosh's two early filing systems: MFS, of the first 400K disks, which has no real folders, and HFS, whose
folders and files are in a B-tree. From Inside Macintosh, volume II chapter 4, and Files chapter 2. A file has two
forks; a resource fork is listed beside its file as "name.rsrc".

Files can be read, but not changed. The disk can be checked for damage (`media/check`). Tests: `mac_damage_tests.cpp`
in `tests/unit/media`.
