<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Game.com

Tiger's Game.com of 1997: Sharp's SM8521, a ROM with a calendar, a calculator and a card game, and a touch screen.

| File | What it is |
|---|---|
| `gamecom.*` | the whole machine: memory, cartridges, keys, the pen and the screen |

It is built from these parts of `src/devices/`: [`soc/sm8521`](../../devices/soc/sm8521).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/gamecom.md`](../../../docs/gamecom.md). `tests/`
holds its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/gamecom`](../../../tests/roms/gamecom).
