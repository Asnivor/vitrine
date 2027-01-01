<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PlayStation memory cards

A PlayStation's memory card ([`devices/storage/memory_card/psx`](../../../devices/storage/memory_card/psx/README.md)):
15 blocks of 8K, with a file of saved games in one or more of them.

Files can be read, added, renamed and deleted. It can be checked for damage (`media/check`). Tests:
`psx_card_media_tests.cpp` in `tests/unit/media`.
