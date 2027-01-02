<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# 3DO

The 3DO Company's Interactive Multiplayer of 1993, as Panasonic, Goldstar and Sanyo built it.

| File | What it is |
|---|---|
| `threedo.*` | the core: models, ROMs, the disc, the settings |
| `controllers.*` | what is plugged in: pad, mouse, light gun, joystick |
| `board.*` | the memory map, the video memory's own commands, the ports |
| `madam.*` | Madam: the memory controller, the transfers, the matrix unit |
| `cel_engine.*` | Madam's cel engine, which draws |
| `clio.*` | Clio: interrupts, timers, the expansion bus |
| `display.*` | the picture's list, and the lines between lines |
| `memory.h` | the DRAM and video RAM, and where Madam places them |

It is built from these parts of `src/devices/`: [`cpu/arm`](../../devices/cpu/arm),
[`sound/dspp`](../../devices/sound/dspp), [`storage/optical/cr560b`](../../devices/storage/optical/cr560b).

Parts follow MAME (`db241df3f0`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/threedo.md`](../../../docs/threedo.md). `tests/`
holds its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/threedo`](../../../tests/roms/threedo).
