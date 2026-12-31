<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# LK-3000

Lexicon's LK-3000 of 1979, a pocket translator with cartridges.

| File | What it is |
|---|---|
| `lk3000.*` | the machine and its cartridges |
| `case.*` | the case: the keys, what stands on them and the picture |

It is built from these parts of `src/devices/`: [`cpu/f8`](../../devices/cpu/f8),
[`io/mk3870_timer`](../../devices/io/mk3870_timer), [`video/dl1416`](../../devices/video/dl1416).

It shares code with these cores: [`handhelds`](../../cores/handhelds).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/lk3000.md`](../../../docs/lk3000.md). `tests/` holds
its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/lk3000`](../../../tests/roms/lk3000).
