<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Macintosh

Apple's Macintoshes with a 68000, 68020, 68030 or 68040, from the 128K to the Quadra 700.

| File | What it is |
|---|---|
| `mac.*` | the compact Macintoshes with a 68000 |
| `portable_mac.*` | the Macintosh Portable |
| `colour_mac.*` | the Macintosh II family and the SE/30 |
| `lc_mac.*` | the LC and its relatives |
| `quadra_mac.*` | the Quadra 700 |
| `board.h` | what the models with a 68020 or later have in common |
| `colour_roms.*` | the ROMs of those models and of their cards |
| `display.*` | the built-in pictures and the video cards' place |
| `keyboard.*` | the keyboards of the first Macintoshes |
| `sound.*` | the first Macintoshes' sound |
| `storage.*` | the floppy drives, the SCSI hard disk and the CD-ROM drive |

It is built from these parts of `src/devices/`: [`bus/nubus`](../../devices/bus/nubus),
[`cpu/mcs48`](../../devices/cpu/mcs48), [`io/adb`](../../devices/io/adb), [`io/egret`](../../devices/io/egret),
[`io/mac_pmu`](../../devices/io/mac_pmu), [`io/pseudovia`](../../devices/io/pseudovia),
[`io/via6522`](../../devices/io/via6522), [`io/z8530`](../../devices/io/z8530),
[`rtc/macrtc`](../../devices/rtc/macrtc), [`sound/asc`](../../devices/sound/asc),
[`sound/dfac`](../../devices/sound/dfac), [`sound/easc`](../../devices/sound/easc),
[`sound/synth`](../../devices/sound/synth), [`storage/ata`](../../devices/storage/ata),
[`storage/floppy/controllers/iwm`](../../devices/storage/floppy/controllers/iwm),
[`storage/floppy/controllers/swim`](../../devices/storage/floppy/controllers/swim),
[`storage/floppy/drives/sony35`](../../devices/storage/floppy/drives/sony35),
[`storage/floppy/formats/mac`](../../devices/storage/floppy/formats/mac),
[`storage/optical/cd_image`](../../devices/storage/optical/cd_image),
[`storage/scsi/apple_cd`](../../devices/storage/scsi/apple_cd),
[`storage/scsi/bus_disk`](../../devices/storage/scsi/bus_disk),
[`storage/scsi/controllers/ncr53c96`](../../devices/storage/scsi/controllers/ncr53c96),
[`storage/scsi/ncr5380`](../../devices/storage/scsi/ncr5380), [`video/ariel`](../../devices/video/ariel),
[`video/dafb`](../../devices/video/dafb), [`video/mdc824`](../../devices/video/mdc824),
[`video/toby`](../../devices/video/toby).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/mac.md`](../../../docs/mac.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/mac`](../../../tests/roms/mac).
