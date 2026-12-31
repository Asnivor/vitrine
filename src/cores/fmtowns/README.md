<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# FM Towns

Fujitsu's FM Towns of 1989 and its successors, and the FM Towns Marty, the console made from it.

| File | What it is |
|---|---|
| `fmtowns.*` | the core: models, settings, slots |
| `board.*` | the memory and port maps, and what joins the chips |
| `processor.*` | the 80386 or 80486 with its connection to the board |
| `cd_drive.*` | the CD-ROM drive: commands, status, data and music |
| `clock.h` | counting clocks that do not divide the master time, without drift |
| `disks.*` | the floppy interface with its drives |
| `firmware.*` | which ROMs a model needs |
| `gamepads.*` | the pads and the mouse |
| `hard_disk_image.*` | a SCSI hard disk's image |
| `keyboard.*` | the keyboard: codes and commands |
| `model.h` | the models and what differs between them |
| `scsi.*` | the SCSI interface |
| `sprites.*` | the sprite unit |
| `video.*` | the CRTC, the two layers and the palettes |

It is built from these parts of `src/devices/`: [`cpu/i80386`](../../devices/cpu/i80386),
[`cpu/x86`](../../devices/cpu/x86), [`io/i8251`](../../devices/io/i8251), [`io/i8253`](../../devices/io/i8253),
[`io/i8259`](../../devices/io/i8259), [`io/msm58321`](../../devices/io/msm58321),
[`io/upd71071`](../../devices/io/upd71071), [`sound/beeper`](../../devices/sound/beeper),
[`sound/rf5c68`](../../devices/sound/rf5c68), [`sound/synth`](../../devices/sound/synth),
[`sound/ym2612`](../../devices/sound/ym2612), [`storage/floppy/analysis`](../../devices/storage/floppy/analysis),
[`storage/floppy/controllers/wd1793`](../../devices/storage/floppy/controllers/wd1793),
[`storage/floppy/formats`](../../devices/storage/floppy/formats),
[`storage/floppy/formats/flux`](../../devices/storage/floppy/formats/flux),
[`storage/floppy/formats/pc98`](../../devices/storage/floppy/formats/pc98),
[`storage/harddisk/image`](../../devices/storage/harddisk/image),
[`storage/optical/cd_image`](../../devices/storage/optical/cd_image),
[`storage/scsi/disk`](../../devices/storage/scsi/disk),
[`video/multisync_monitor`](../../devices/video/multisync_monitor).

Parts follow MAME (`db241df3f0`), Tsugaru (`778cfd6898`). The head of each file says what was taken and under which
licence.

What is emulated, how it was checked and what is open is in [`docs/fmtowns.md`](../../../docs/fmtowns.md). `tests/`
holds its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/fmtowns`](../../../tests/roms/fmtowns).
