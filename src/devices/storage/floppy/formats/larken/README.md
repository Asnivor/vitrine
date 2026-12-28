<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Larken LDOS

The ZX81's Larken disks (`.lark`): 80 tracks of 1,984 bytes as the LDOS ROM moves them, and their directory. Vitrine's own,
from a disassembly of the ROM; it was in `src/cores/zx81/zx81_disk.cpp`, which still models the controller. The tests are
the core's and `tests/unit/media/odd_disk_tests.cpp`. Format-level tests are in
`src/devices/storage/floppy/formats/larken/tests/larken_tests.cpp`.
