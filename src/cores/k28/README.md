<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# K-2-8 (Talking Teacher)

Tiger's K-2-8, model 7-232, which Coleco sold as the Talking Teacher.

| File | What it is |
|---|---|
| `k28.*` | the machine: the two processors, the speech chip and the display |
| `case.*` | the case: the keys, their lines and the picture |

It is built from these parts of `src/devices/`: [`cpu/smc1102`](../../devices/cpu/smc1102),
[`cpu/tms1000`](../../devices/cpu/tms1000), [`sound/tms5110`](../../devices/sound/tms5110).

It shares code with these cores: [`handhelds`](../../cores/handhelds), [`tms1000`](../../cores/tms1000).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/k28.md`](../../../docs/k28.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/k28`](../../../tests/roms/k28).
