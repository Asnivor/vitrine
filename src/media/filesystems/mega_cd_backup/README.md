<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Mega-CD's backup RAM

The Mega-CD's backup RAM, its own or the cartridge's
([`devices/storage/memory_card/mega_cd`](../../../devices/storage/memory_card/mega_cd/README.md)). A save is only its
name and its data, so a file of it is the data.

Files can be read, added, renamed and deleted. It can be checked for damage (`media/check`). Tests:
`mega_cd_backup_media_tests.cpp` in `tests/unit/media`.
