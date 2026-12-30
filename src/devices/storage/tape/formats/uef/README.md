<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# UEF tape

Reads gzipped and plain UEF tape archives and converts Acorn chunks to FSK pulses for the shared
tape deck. It is used by the BBC Micro and Acorn Electron, whose Serial ULAs decode the signal.

Derived from: beebjit @ 0470fbca06 `tape_uef.c` by Chris Evans, GPL-3.0.

Unit tests: `src/devices/storage/tape/tests/uef_tests.cpp`.
