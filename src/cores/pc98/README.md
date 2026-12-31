<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PC-98

NEC's PC-9801 and PC-9821 series.

| File | What it is |
|---|---|
| `pc98.*` | the core: models, settings, slots |
| `board.*` | the ports and what is wired to what |
| `processors.*` | the V30, 80286, 80386 or 80486 with its connection to the board |
| `video.*` | the text, the character generator and the picture put together |
| `graphics_memory.*` | the graphics planes with the GRCG and the EGC |
| `pegc.*` | the PC-9821's mode of 256 colours |
| `disks.*` | the floppy drives behind both of their interfaces |
| `sasi.*` | the SASI hard disk interface |
| `ide.*` | the IDE interface with its hard disks and CD-ROM drive |
| `hard_disk_image.*` | the hard disk images' formats |
| `keyboard.*` | the keyboard at its serial link |
| `mouse.*` | the bus mouse |
| `sound_boards.*` | the sound boards in the slots |
| `firmware.*` | which ROMs a model needs |
| `model.h` | the models and what differs between them |
| `clock.h` | the master time, a multiple of every clock on the board |

It is built from these parts of `src/devices/`: [`cpu/i80286`](../../devices/cpu/i80286),
[`cpu/i80386`](../../devices/cpu/i80386), [`cpu/v30`](../../devices/cpu/v30), [`cpu/x86`](../../devices/cpu/x86),
[`cpu/x87`](../../devices/cpu/x87), [`io/i8237`](../../devices/io/i8237), [`io/i8251`](../../devices/io/i8251),
[`io/i8253`](../../devices/io/i8253), [`io/i8259`](../../devices/io/i8259), [`io/mpu401`](../../devices/io/mpu401),
[`io/ppi8255`](../../devices/io/ppi8255), [`io/upd4990a`](../../devices/io/upd4990a),
[`sound/synth`](../../devices/sound/synth), [`sound/ymopn`](../../devices/sound/ymopn),
[`storage/floppy/analysis`](../../devices/storage/floppy/analysis),
[`storage/floppy/controllers/upd765`](../../devices/storage/floppy/controllers/upd765),
[`storage/floppy/formats`](../../devices/storage/floppy/formats),
[`storage/floppy/formats/flux`](../../devices/storage/floppy/formats/flux),
[`storage/floppy/formats/pc98`](../../devices/storage/floppy/formats/pc98),
[`storage/harddisk/image`](../../devices/storage/harddisk/image), [`storage/ide`](../../devices/storage/ide),
[`storage/optical/cd_image`](../../devices/storage/optical/cd_image),
[`video/multisync_monitor`](../../devices/video/multisync_monitor), [`video/upd7220`](../../devices/video/upd7220).

Parts follow MAME (`db241df3f0`), Neko Project II kai (`5939e0c6d5`). The head of each file says what was taken and
under which licence.

What is emulated, how it was checked and what is open is in [`docs/pc98.md`](../../../docs/pc98.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/pc98`](../../../tests/roms/pc98).
