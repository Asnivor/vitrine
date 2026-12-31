<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TI-99/2

Texas Instruments' TI-99/2 of 1983, which was never sold.

| File | What it is |
|---|---|
| `ti992.*` | the computer: the TMS9995, the memory map, the serial bus |
| `picture.h` | the picture, made by a gate array out of the processor's memory |
| `keyboard.*` | the keyboard's contacts |

It is built from these parts of `src/devices/`: [`bus/hexbus`](../../devices/bus/hexbus),
[`cpu/tms9900`](../../devices/cpu/tms9900), [`storage/drives/hx5102`](../../devices/storage/drives/hx5102).

It shares code with these cores: [`ti99`](../../cores/ti99), [`ti998`](../../cores/ti998), [`tutor`](../../cores/tutor).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/ti992.md`](../../../docs/ti992.md). `tests/` holds
its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/ti992`](../../../tests/roms/ti992).
