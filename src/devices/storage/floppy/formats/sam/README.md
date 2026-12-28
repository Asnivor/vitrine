<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# SAM Coupé disk formats

Recognises and loads SAM-specific SAD, SDF and SBT disk images, and dispatches common
disk formats to the shared disk-image loaders. SAD and SDF retain their sector and
track metadata; SBT converts a boot table file into an MGT disk containing `autoExec`.

Used by the SAM Coupé core. The format layouts follow the SAD, SDF and SAMdisk
definitions named in the source comments.

Tests: `src/devices/storage/floppy/formats/sam/tests/sam_formats_tests.cpp`.
