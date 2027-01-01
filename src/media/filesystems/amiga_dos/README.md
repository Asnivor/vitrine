<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# AmigaDOS: OFS and FFS

AmigaDOS's own filing systems, the old (OFS) and the fast (FFS), on floppies and on hard disk partitions. From the
AmigaDOS Technical Reference Manual's chapter on the disk structure.

Files can be read, added, renamed and deleted, and folders made. The disk can be checked for damage (`media/check`).

`amiga_text.*` has the Amiga's letters and protection bits as text, which PFS3 uses as well. Tests:
`amiga_dos_damage_tests.cpp` in `tests/unit/media`.
