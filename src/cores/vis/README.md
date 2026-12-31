<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Tandy VIS

Tandy's Video Information System of 1992, sold as the Memorex VIS: a PC AT for the television with Modular Windows in
its ROM.

| File | What it is |
|---|---|
| `vis.*` | the console: the 80286 board, the picture, the CD drive, the hand controllers |
| `pcm.*` | the sampled sound |

It is built from these parts of `src/devices/`: [`cpu/i80286`](../../devices/cpu/i80286),
[`io/i8042`](../../devices/io/i8042), [`io/i8237`](../../devices/io/i8237), [`io/i8253`](../../devices/io/i8253),
[`io/i8259`](../../devices/io/i8259), [`sound/ymopl`](../../devices/sound/ymopl),
[`storage/memory_card/ds6417`](../../devices/storage/memory_card/ds6417),
[`storage/optical/mitsumi_cd`](../../devices/storage/optical/mitsumi_cd),
[`video/ega_vga`](../../devices/video/ega_vga).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/vis.md`](../../../docs/vis.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/vis`](../../../tests/roms/vis).
