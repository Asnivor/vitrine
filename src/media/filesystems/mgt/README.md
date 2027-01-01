<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# DISCiPLE and +D, SAMDOS and MasterDOS

The filing system of Miles Gordon's disk interfaces, the DISCiPLE and +D, and of the SAM Coupé's SAMDOS and MasterDOS:
ten sectors of 512 bytes a track, a directory of 80 files on the first side's first four tracks, and each file a chain
of sectors that end in the next one's track and number.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`mgt_damage_tests.cpp` in `tests/unit/media`.
