<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# CD-i

Philips' CD-i players of 1991 with the first of their boards, the "Mono-I".

| File | What it is |
|---|---|
| `cdi.*` | the player: the memory map, the SCC68070, the picture's two planes, the disc and the sound |
| `slave.*` | the 68HC05 that reads the pointing device, by its behaviour |

It is built from these parts of `src/devices/`: [`rtc/mk48t08`](../../devices/rtc/mk48t08),
[`soc/scc68070`](../../devices/soc/scc68070), [`storage/optical/cdic`](../../devices/storage/optical/cdic),
[`video/mcd212`](../../devices/video/mcd212).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/cdi.md`](../../../docs/cdi.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/cdi`](../../../tests/roms/cdi).
