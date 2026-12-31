<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# WonderSwan

Bandai's WonderSwan of 1999, the WonderSwan Color of 2000 and the SwanCrystal of 2002.

| File | What it is |
|---|---|
| `wonderswan.*` | the console: the memory map, the screen held level or upright, the models |
| `cartridge.*` | the cartridges: banks, saves, the clock |

It is built from these parts of `src/devices/`: [`nvram/mbm29dl400`](../../devices/nvram/mbm29dl400),
[`rtc/s3511`](../../devices/rtc/s3511), [`soc/aswan`](../../devices/soc/aswan).

Parts follow ares (`620acad1fa`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/wonderswan.md`](../../../docs/wonderswan.md).
`tests/` holds its tests, some of which need the machine's own ROMs or software and are skipped without them; the test
ROM is in [`tests/roms/wonderswan`](../../../tests/roms/wonderswan).
