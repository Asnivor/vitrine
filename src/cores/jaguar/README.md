<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Jaguar

Atari's Jaguar of 1993, with the Jaguar CD of 1995.

| File | What it is |
|---|---|
| `jaguar.*` | the core and the 68000 |
| `board.*` | the memory map, how long each access takes, and the interrupts between the chips |
| `tom.*` | Tom: the GPU, the picture's registers, the memory controller |
| `jerry.*` | Jerry: the DSP, the sound, the timers, the pads |
| `object_processor.*` | the object processor, which draws each line from a list |
| `blitter.*` | the Blitter |
| `cd_unit.*` | the CD drive and Butch, its interface chip |
| `program_file.*` | the kinds of files that programs come in, and where each part goes |
| `memory.h` | what is on Tom's 64-bit bus |

It is built from these parts of `src/devices/`: [`cpu/jrisc`](../../devices/cpu/jrisc),
[`nvram/at29c010`](../../devices/nvram/at29c010), [`nvram/nmc93c46`](../../devices/nvram/nmc93c46), [`storage/optical/cd_image`](../../devices/storage/optical/cd_image).

Parts follow MAME (`db241df3f0`), Virtual Jaguar (`96f7edcc74`). The head of each file says what was taken and under
which licence.

What is emulated, how it was checked and what is open is in [`docs/jaguar.md`](../../../docs/jaguar.md). `tests/` holds
its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/jaguar`](../../../tests/roms/jaguar).
