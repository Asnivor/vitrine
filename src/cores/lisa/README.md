<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Lisa

Apple's Lisa of 1983, with the Lisa 2, 2/10 and Macintosh XL.

| File | What it is |
|---|---|
| `lisa.*` | the computer: the memory maps, the wiring, the models |
| `mmu.*` | the memory management unit |
| `video.*` | the picture, whose timing is in a PROM |
| `keyboard.*` | the keyboard with its own 8049 |
| `sound.*` | the loudspeaker |
| `storage.*` | the Twiggy and Sony drives, the ProFile and the inner hard disk |

It is built from these parts of `src/devices/`: [`cpu/cop400`](../../devices/cpu/cop400),
[`cpu/mcs48`](../../devices/cpu/mcs48), [`io/via6522`](../../devices/io/via6522), [`io/z8530`](../../devices/io/z8530),
[`sound/synth`](../../devices/sound/synth),
[`storage/floppy/controllers/lisa_fdc`](../../devices/storage/floppy/controllers/lisa_fdc),
[`storage/floppy/drives/sony35`](../../devices/storage/floppy/drives/sony35),
[`storage/floppy/drives/twiggy`](../../devices/storage/floppy/drives/twiggy),
[`storage/floppy/formats/mac`](../../devices/storage/floppy/formats/mac),
[`storage/floppy/formats/twiggy`](../../devices/storage/floppy/formats/twiggy),
[`storage/hard_disk/profile`](../../devices/storage/hard_disk/profile).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/lisa.md`](../../../docs/lisa.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/lisa`](../../../tests/roms/lisa).
