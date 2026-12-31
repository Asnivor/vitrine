<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PC-FX

NEC's PC-FX of 1994, the PC Engine's successor, made to play films from CD.

| File | What it is |
|---|---|
| `pcfx.*` | the console: the V810, the memory map, the picture chips joined, the disc |
| `ports.h` | the pads, the interrupt controller and the timer |

It is built from these parts of `src/devices/`: [`cpu/v810`](../../devices/cpu/v810),
[`sound/huc6230`](../../devices/sound/huc6230), [`storage/scsi/nec_cd_fx`](../../devices/storage/scsi/nec_cd_fx),
[`video/huc6261`](../../devices/video/huc6261), [`video/huc6270`](../../devices/video/huc6270),
[`video/huc6271`](../../devices/video/huc6271), [`video/huc6272`](../../devices/video/huc6272).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/pcfx.md`](../../../docs/pcfx.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/pcfx`](../../../tests/roms/pcfx).
