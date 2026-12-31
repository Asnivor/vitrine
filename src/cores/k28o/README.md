<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# K-2-8 (1981)

Tiger's first K-2-8 of 1981, models 7-230 and 7-231.

| File | What it is |
|---|---|
| `k28o.*` | the machine: the 8021, the speech chip, its memory and the display |
| `case.*` | the case: the keys, their lines and the picture |

It is built from these parts of `src/devices/`: [`cpu/mcs48`](../../devices/cpu/mcs48),
[`sound/sc01a`](../../devices/sound/sc01a), [`sound/tms6100`](../../devices/sound/tms6100),
[`video/mm5445`](../../devices/video/mm5445).

It shares code with these cores: [`handhelds`](../../cores/handhelds).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/k28o.md`](../../../docs/k28o.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/k28o`](../../../tests/roms/k28o).
