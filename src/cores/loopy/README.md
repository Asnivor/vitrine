<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Loopy

Casio's Loopy of 1995, a console that prints stickers.

| File | What it is |
|---|---|
| `loopy.*` | the console: the SH7021, the memory map, the cartridges, the pads and the mouse |
| `seal_printer.h` | the stickers: what the console's ROM has been asked to print, as a picture |

It is built from these parts of `src/devices/`: [`cpu/sh1`](../../devices/cpu/sh1),
[`sound/upd937`](../../devices/sound/upd937), [`storage/cartridge/loopy`](../../devices/storage/cartridge/loopy),
[`video/rh7500`](../../devices/video/rh7500).

Parts follow Gloopy (`a87f853d21`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/loopy.md`](../../../docs/loopy.md). `tests/` holds
its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/loopy`](../../../tests/roms/loopy).
