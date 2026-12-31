<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# X68000

Sharp's X68000 of 1987 and its successors, up to the X68030.

| File | What it is |
|---|---|
| `x68000.*` | the computer: the wiring, the memory map, the models |
| `bus.h` | how long the accesses to each chip wait |
| `video.*` | the CRTC, the text, graphics and sprite layers, and their mixing |
| `disks.*` | the floppy drives and the hard disk's slot |
| `sasi.*` | the SASI hard disk interface |
| `keyboard.*` | the keyboard at its serial link |
| `gamepads.*` | the joysticks and pads |
| `firmware.*` | which ROMs a model needs |

It is built from these parts of `src/devices/`: [`io/hd63450`](../../devices/io/hd63450),
[`io/mc68901`](../../devices/io/mc68901), [`io/ppi8255`](../../devices/io/ppi8255),
[`io/rp5c15`](../../devices/io/rp5c15), [`io/ym3802`](../../devices/io/ym3802), [`io/z8530`](../../devices/io/z8530),
[`sound/msm6258`](../../devices/sound/msm6258), [`sound/synth`](../../devices/sound/synth),
[`sound/ym2151`](../../devices/sound/ym2151), [`storage/floppy/analysis`](../../devices/storage/floppy/analysis),
[`storage/floppy/controllers/upd765`](../../devices/storage/floppy/controllers/upd765),
[`storage/floppy/formats`](../../devices/storage/floppy/formats),
[`storage/floppy/formats/d88`](../../devices/storage/floppy/formats/d88),
[`storage/floppy/formats/flux`](../../devices/storage/floppy/formats/flux),
[`storage/floppy/formats/x68000`](../../devices/storage/floppy/formats/x68000),
[`storage/harddisk/image`](../../devices/storage/harddisk/image),
[`storage/scsi/controllers/mb89352`](../../devices/storage/scsi/controllers/mb89352),
[`video/multisync_monitor`](../../devices/video/multisync_monitor).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/x68000.md`](../../../docs/x68000.md). `tests/` holds
its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/x68000`](../../../tests/roms/x68000).
