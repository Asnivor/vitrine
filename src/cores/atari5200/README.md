<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari 5200 SuperSystem

`atari5200.cpp` is the console, `cartridge.*` the boards in its slot and `controls.*` the sticks, the keypads and the Trak-Ball. How
ANTIC and POKEY reach the processor and what the television shows come from the computers' core, `src/cores/atari800/bus_timing.h` and
`screen.*`. What it does, how it was checked and what is open is in [`docs/atari5200.md`](../../../docs/atari5200.md).

The chips are `src/devices/video/antic/`, `src/devices/video/gtia/` and `src/devices/sound/pokey/`. `tests/` has `[atari5200]`, partly
with real cartridges, which are local.
