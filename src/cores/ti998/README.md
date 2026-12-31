<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TI-99/8

Texas Instruments' TI-99/8 of 1983, the TI-99/4A's successor, which was never sold.

| File | What it is |
|---|---|
| `ti998.*` | the computer: the TMS9995, both address maps, the waits, the serial bus |
| `mapper.h` | the memory mapper |
| `keyboard.*` | the keyboard's contacts |
| `slots.h` | the command modules and the cassette recorder |

It is built from these parts of `src/devices/`: [`bus/hexbus`](../../devices/bus/hexbus),
[`cpu/tms9900`](../../devices/cpu/tms9900), [`io/tms9901`](../../devices/io/tms9901),
[`sound/sn76489`](../../devices/sound/sn76489), [`storage/drives/hx5102`](../../devices/storage/drives/hx5102),
[`storage/floppy/drives`](../../devices/storage/floppy/drives),
[`storage/floppy/formats/flux`](../../devices/storage/floppy/formats/flux),
[`video/tms9918`](../../devices/video/tms9918).

It shares code with these cores: [`ti99`](../../cores/ti99), [`tutor`](../../cores/tutor).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/ti998.md`](../../../docs/ti998.md). `tests/` holds
its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/ti998`](../../../tests/roms/ti998).
