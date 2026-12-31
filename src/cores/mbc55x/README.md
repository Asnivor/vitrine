<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MBC-550 family

Sanyo's MBC-550 family of 1983: 8088 machines with a picture of three planes.

| File | What it is |
|---|---|
| `mbc55x.*` | the core: models, settings, slots |
| `machine.*` | the board: the memory, the ports, the picture, the game port |
| `keyboard.*` | the keyboard's matrix and characters |

It is built from these parts of `src/devices/`: [`io/i8251`](../../devices/io/i8251),
[`io/i8253`](../../devices/io/i8253), [`io/i8259`](../../devices/io/i8259), [`io/ppi8255`](../../devices/io/ppi8255),
[`storage/floppy/controllers/wd1793`](../../devices/storage/floppy/controllers/wd1793),
[`video/crtc6845`](../../devices/video/crtc6845).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/mbc55x.md`](../../../docs/mbc55x.md). `tests/` holds
its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/mbc55x`](../../../tests/roms/mbc55x).
