<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PocketStation

Sony's PocketStation of 1999: a memory card for the PlayStation with a display and buttons.

| File | What it is |
|---|---|
| `pockstat.*` | the whole machine: the ARM7TDMI, the flash memory, the clock, the display, the keys |

It is built from these parts of `src/devices/`: [`cpu/arm`](../../devices/cpu/arm),
[`storage/memory_card/psx`](../../devices/storage/memory_card/psx).

What is emulated, how it was checked and what is open is in [`docs/pockstat.md`](../../../docs/pockstat.md). `tests/`
holds its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/pockstat`](../../../tests/roms/pockstat).
