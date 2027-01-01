<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ZX Microdrive cartridges

The ZX Interface 1's microdrive cartridges, as an .mdr image has them: up to 254 sectors, each a header, a record's
descriptor and 512 bytes. A file is the records of one name, in order of number. From Ian Logan's Spectrum Microdrive
Book and the ROM's own layout.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`microdrive_damage_tests.cpp` in `tests/unit/media`.
