<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# EOS (Coleco Adam)

Coleco Adam EOS: 1024-byte blocks. Block 1 starts the directory, with 39 entries of 26 bytes per block. The first
entry is the volume; file names end in 03h and the entry carries a contiguous block run and the date.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`adam_eos_damage_tests.cpp`, `adam_eos_edit_tests.cpp` in `tests/unit/media`.
