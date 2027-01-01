<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# FLEX (6800 and 6809)

FLEX for the 6800/6809: 256-byte sectors, tracks numbered from zero and sectors from one. Track zero sector three is
the system record and sector five starts the directory; directory and file sectors link with track/sector pairs.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`flex_damage_tests.cpp` in `tests/unit/media`.
