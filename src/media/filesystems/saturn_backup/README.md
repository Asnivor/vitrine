<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Saturn's backup memory

A Saturn's backup memory
([`devices/storage/memory_card/saturn`](../../../devices/storage/memory_card/saturn/README.md)). Its saves are listed
as .bup files, which keep the comment, the language and the date.

Files can be read, added, renamed and deleted. It can be checked for damage (`media/check`). Tests:
`saturn_backup_media_tests.cpp` in `tests/unit/media`.
