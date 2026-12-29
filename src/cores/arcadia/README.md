<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Emerson Arcadia 2001 and its relatives

`arcadia.cpp` is the console and `cartridge.h` where a cartridge's 4K blocks go. The sticks are `src/cores/vc4000/sticks.h`. What it does,
how it was checked and what is open is in [`docs/arcadia.md`](../../../docs/arcadia.md).

The processor is `src/devices/cpu/s2650/`, the picture, sound, inputs and memory `src/devices/video/s2637/`. `tests/` has `[arcadia]`,
partly with real cartridges, which are local.
