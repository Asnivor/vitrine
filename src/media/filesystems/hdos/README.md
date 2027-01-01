<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# HDOS (Heath H8 and H89)

HDOS's, Heath's system for the H8 and the H89: sectors of 256 bytes in groups of a few. Sector 9 is the label, which
says where the directory and the table of groups are; a file is a chain of groups in that table. Worked out from the
disks of HDOS 1.6, 2.0 and 3.0.

Files can be read, but not changed. The disk can be checked for damage (`media/check`). Tests: `hdos_check_tests.cpp`,
`hdos_damage_tests.cpp` in `tests/unit/media`.
