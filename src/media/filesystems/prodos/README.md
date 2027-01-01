<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ProDOS and SOS (Apple II, IIGS, III)

ProDOS, the Apple II's and IIGS's (and SOS, the Apple III's): blocks of 512 bytes, folders, and files whose blocks are
listed in index blocks when there is more than one. From Apple's ProDOS 8 Technical Reference Manual, appendix B, and
the GS/OS manual's for files with a resource fork.

Files can be read, added, renamed and deleted, and folders made. The disk can be checked for damage (`media/check`).
Tests: `prodos_damage_tests.cpp` in `tests/unit/media`.
