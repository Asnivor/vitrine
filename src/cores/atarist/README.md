<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari ST

Atari's ST of 1985 and the Mega ST, STacy, STE and Mega STE that followed it.

| File | What it is |
|---|---|
| `atarist.*` | the machine: the memory map, the wiring, the picture, the models and settings |
| `acsi.*` | the hard disk port with up to two disks |
| `blitter.*` | the Blitter |
| `disks.*` | the DMA chip, the WD1772 with two floppy drives, the hard disk port and the cartridge slot |
| `dma_sound.*` | the STE's sampled sound and the Microwire link to its mixer |
| `ikbd.*` | the keyboard's own HD6301 running its ROM |
| `ikbd_protocol.*` | the same keyboard without the ROM: its commands and reports, after Atari's protocol document |
| `mega_ste.*` | what the Mega STE adds: the faster processor with its cache, the interrupt control unit, two more serial ports |
| `ports.*` | what is plugged into the parallel port |

It is built from these parts of `src/devices/`: [`cpu/m6801`](../../devices/cpu/m6801),
[`io/mc6850`](../../devices/io/mc6850), [`io/mc68901`](../../devices/io/mc68901),
[`io/rp5c15`](../../devices/io/rp5c15), [`io/z8530`](../../devices/io/z8530),
[`sound/ay3891x`](../../devices/sound/ay3891x), [`sound/lmc1992`](../../devices/sound/lmc1992),
[`sound/synth`](../../devices/sound/synth),
[`storage/floppy/controllers/wd1772`](../../devices/storage/floppy/controllers/wd1772),
[`storage/floppy/formats/atarist`](../../devices/storage/floppy/formats/atarist),
[`storage/floppy/formats/flux`](../../devices/storage/floppy/formats/flux),
[`storage/harddisk/image`](../../devices/storage/harddisk/image),
[`storage/scsi/disk`](../../devices/storage/scsi/disk),
[`video/multisync_monitor`](../../devices/video/multisync_monitor).

Parts follow Hatari (`7deb4ff4c4`), MAME (`db241df3f0`). The head of each file says what was taken and under which
licence.

What is emulated, how it was checked and what is open is in [`docs/atarist.md`](../../../docs/atarist.md). `tests/`
holds its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/atarist`](../../../tests/roms/atarist).
