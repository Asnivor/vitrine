<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Neo Geo Pocket

SNK's Neo Geo Pocket of 1998 and the Neo Geo Pocket Color of 1999.

| File | What it is |
|---|---|
| `ngp.*` | the console: the memory map, the two processors, the clock, the keys |
| `cartridge.*` | the cartridges' flash chips |

It is built from these parts of `src/devices/`: [`cpu/tlcs900h`](../../devices/cpu/tlcs900h),
[`cpu/z80`](../../devices/cpu/z80), [`nvram/ngp_flash`](../../devices/nvram/ngp_flash),
[`soc/tmp95c061`](../../devices/soc/tmp95c061), [`sound/t6w28`](../../devices/sound/t6w28),
[`video/k1ge`](../../devices/video/k1ge).

Parts follow ares (`620acad1fa`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/ngp.md`](../../../docs/ngp.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/ngp`](../../../tests/roms/ngp).
