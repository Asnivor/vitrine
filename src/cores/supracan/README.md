<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Super A'Can

Funtech's Super A'Can of 1995, sold in Taiwan.

| File | What it is |
|---|---|
| `supracan.*` | the console: the 68000, the 6502 for the sound, the memory maps, the transfers, the pads |
| `lockout.h` | the exchange with the cartridge's lockout chip |

It is built from these parts of `src/devices/`: [`cpu/m6502`](../../devices/cpu/m6502),
[`sound/um6619`](../../devices/sound/um6619),
[`storage/cartridge/super_acan`](../../devices/storage/cartridge/super_acan),
[`video/um6618`](../../devices/video/um6618).

Parts follow Funacan (`7517ca0727`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/supracan.md`](../../../docs/supracan.md). `tests/`
holds its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/supracan`](../../../tests/roms/supracan).
