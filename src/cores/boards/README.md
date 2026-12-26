<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Single-board computers

Machines whose screen is a row of digits and whose keyboard is a keypad: the KIM-1, SYM-1, AIM 65, TEC-1, PMI-80, LC 80, MK14,
Instructor 50 and ET-3400. Each is a core of its own, with its document in `docs/`; what they share is here.

| File | |
|---|---|
| `drawing` | lines, boxes, circles and letters on a picture, with integer arithmetic only |
| `panel` | `LightMeter`: how long each segment was lit in a frame, and so how bright it looks. `BoardPanel`: the board's picture with its digits, lamps, rasters and keys, and where each key is, for the mouse |
| `board_machine` | the base class: the keyboard, the program slot that puts a file in memory, the picture, the `Display` memory domain |
| `kim_receiver.h` | the KIM-1's tape receiver, which tells 3700 from 2400 Hz |
| `aim_printer.h` | the AIM 65's thermal printer |

Parts that other machines could use are in `src/devices`: `cpu/scmp`, `cpu/s2650`, `io/mos6530`, `io/ins8154`, `video/dl1416`,
`storage/program/memory_image` and `storage/tape/formats/kim_tape`.
