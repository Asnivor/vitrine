<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PFS3 (Amiga hard disks)

The Professional File System of the Amiga's hard disks (PFS3). Written from a description of its layout in prose
([`docs/pfs3.md`](../../../../docs/pfs3.md)), and from what real volumes hold; no one else's code was read for it.

Files can be read, but not changed. The disk can be checked for damage (`media/check`). Tests: `pfs3_damage_tests.cpp`
in `tests/unit/media`.
