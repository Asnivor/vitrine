<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Virtual Boy

Nintendo's Virtual Boy of 1995: a picture for each eye in four shades of red.

| File | What it is |
|---|---|
| `vboy.*` | the console: the V810, the memory map, the cartridges, both eyes' pictures |
| `ports.h` | the small parts beside the processor: the timer, the pad, the link |

It is built from these parts of `src/devices/`: [`cpu/v810`](../../devices/cpu/v810),
[`sound/vboy_vsu`](../../devices/sound/vboy_vsu), [`video/vboy_vip`](../../devices/video/vboy_vip).

What is emulated, how it was checked and what is open is in [`docs/vboy.md`](../../../docs/vboy.md). `tests/` holds its
tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/vboy`](../../../tests/roms/vboy).
