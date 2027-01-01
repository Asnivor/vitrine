<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# HP LIF (Logical Interchange Format)

HP Logical Interchange Format: sector 0 has 8000h, a six-byte label and the directory's sector and length. Directory
entries are 32 bytes, with a 10-byte name, a 16-bit type, a first sector, a sector length, BCD date and 8001h. In the
last four the Series 80 has the length in bytes and a record's.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`hp_lif_damage_tests.cpp` in `tests/unit/media`.
