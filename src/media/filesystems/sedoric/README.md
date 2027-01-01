<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sedoric (Oric)

Sedoric, the Oric's disk system: 256-byte sectors, numbered from 1, with track 20 reserved for its disk settings,
bitmap and directory. Files point to descriptor sectors, which point to one or more chains of 256-byte data sectors.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`sedoric_damage_tests.cpp`, `sedoric_edit_tests.cpp` in `tests/unit/media`.
