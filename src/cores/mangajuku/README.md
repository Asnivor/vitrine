<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Design Master Denshi Mangajuku

Bandai's drawing toy of 1995, with a liquid crystal display that a pen works.

| File | What it is |
|---|---|
| `mangajuku.*` | the whole machine: the H8/328, the gate array, the memory, the pen and the cartridges |

It is built from these parts of `src/devices/`: [`soc/h8_328`](../../devices/soc/h8_328),
[`storage/cartridge/mangajuku`](../../devices/storage/cartridge/mangajuku).

What is emulated, how it was checked and what is open is in [`docs/mangajuku.md`](../../../docs/mangajuku.md). `tests/`
holds its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/mangajuku`](../../../tests/roms/mangajuku).
