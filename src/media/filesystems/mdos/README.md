<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MDOS (Didaktik 40 and 80)

MDOS, the Didaktik 40 and 80's: sectors of 512 bytes, the first about the disk (its cylinders and sectors a track at
B2h and B3h). Sectors 1 to 5 say which sector follows which, 12 bits each and 341 to a sector: 0 is free, C00h ends an
empty file, E00h and up end one and say how many bytes of the last sector count, DDDh and DFFh are not for files. The
directory is sectors 6 to 13. Worked out from TOSEC's disks.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`mdos_damage_tests.cpp` in `tests/unit/media`.
