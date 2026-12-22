<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# +3DOS disk-file writer

Creates extended `.dsk` images for standard +3DOS disks and for tapes converted to
disk. It writes the 128-byte +3DOS file headers, 40-track catalogue layout and 512-byte
sector placement, plus optional raw areas for machines whose loaders need disk space
outside the normal +3DOS file system.

Used by the ZX Spectrum core's tape-to-disk tool. It is an original Vitrine implementation
of the +3DOS catalogue and sector layout; no source project is recorded in the code.

Tests for the public writer and disk analyser are in `tests/plus3dos_tests.cpp`.
