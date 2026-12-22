<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 80286

`I80286<Link>`, an instance of [X86Core](../x86/core/README.md): real mode, protected mode with its descriptor checks, gates and task
switches, and LOADALL.

Vitrine's own, not ported, but for the signed division's steps (see X86Core).

Tests: `tests/i80286_sst_tests.cpp` runs SingleStepTests' recordings of a real Harris 80C286 in real mode, with every flag
compared. `../x86/tests/protected_mode_tests.cpp` has protected mode, for which no recordings exist.
