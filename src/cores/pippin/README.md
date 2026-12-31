<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Pippin

Apple's and Bandai's Pippin of 1996: a Power Macintosh for the television.

| File | What it is |
|---|---|
| `pippin.*` | the console: the memory map, the PowerPC 603, the input and output chip, the disc, the pads |

It is built from these parts of `src/devices/`: [`cpu/ppc603`](../../devices/cpu/ppc603),
[`io/adb_gs`](../../devices/io/adb_gs), [`io/cuda`](../../devices/io/cuda), [`io/dbdma`](../../devices/io/dbdma),
[`io/grand_central`](../../devices/io/grand_central), [`io/i2c_registers`](../../devices/io/i2c_registers),
[`io/via6522`](../../devices/io/via6522), [`io/z8530`](../../devices/io/z8530),
[`nvram/am29f040`](../../devices/nvram/am29f040), [`rtc/macrtc`](../../devices/rtc/macrtc),
[`sound/awacs`](../../devices/sound/awacs), [`storage/scsi/apple_cd`](../../devices/storage/scsi/apple_cd),
[`storage/scsi/controllers/mesh`](../../devices/storage/scsi/controllers/mesh),
[`storage/scsi/controllers/ncr53c96`](../../devices/storage/scsi/controllers/ncr53c96),
[`video/taos`](../../devices/video/taos).

Parts follow DingusPPC (`82aa59be4a`), MAME (`0e74339f6b`). The head of each file says what was taken and under which
licence.

What is emulated, how it was checked and what is open is in [`docs/pippin.md`](../../../docs/pippin.md). `tests/` holds
its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/pippin`](../../../tests/roms/pippin).
