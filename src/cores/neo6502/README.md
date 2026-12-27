<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Neo6502

Status, loading and what is open: [`docs/neo6502.md`](../../../docs/neo6502.md).

| File | What it is |
|---|---|
| `neo6502.cpp` | the machine: the 65C02, the clock, the USB devices, the stick's slot |
| `board.cpp` | the RP2040's side of FF00: what each call does |
| `memory.h` | the three memories that calls reach |
| `display.cpp`, `drawing.cpp` | the console, palette and turtle; shapes, text and pictures |
| `sprites.cpp`, `tilemap.cpp`, `blitter.cpp` | as they are called |
| `editor.cpp` | the full-screen editor that BASIC's EDIT uses |
| `maths.cpp` | numbers, and printing them, with the same results on every computer |
| `sound.cpp` | four channels, their queues and the effects |
| `files.cpp` | the files on the stick, over `devices/storage/sd_card`'s FAT |
| `input.cpp`, `keyboard.cpp` | what the board makes of its USB devices; the keyboard on the screen |
| `programs.cpp` | sticks made for single programs |
| `data_tables.cpp` | the letters, palette, pointers, key layouts and sound effects, taken from the firmware |

Everything but `neo6502.cpp`, `keyboard.cpp`, `memory.h` and `programs.cpp` is derived from neo6502-firmware (MIT), and says so.
