<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# System 88 (PolyMorphic's Poly-8813)

PolyMorphic's System 88, the Poly-8813's (its System Programmer's Guide, section 2). The directory is the first four
sectors; each file is one piece of the disk, and its length is known only to the sector. A file "DX" is a directory of
the same form.

Files can be read, added, renamed and deleted. The disk can be checked for damage (`media/check`). Tests:
`polymorphic_edit_tests.cpp` in `tests/unit/media`.
