# Vector-06C

The Soviet home computer of 1987. What it does, how it was checked and what is open is in
[`docs/vector06.md`](../../../docs/vector06.md).

| File | Contents |
|---|---|
| `vector06.h/.cpp` | The machine: memory, RAM disks, ports, machine cycles, sound, media, settings and the factory |
| `video.h/.cpp` | The picture: planes, palette, border, scroll and the 512-dot mode, drawn as the beam goes |
| `keyboard.h/.cpp` | The keyboard's matrix, its rows and Latin and Cyrillic legends |
| `tests/` | `[vector06]`; most need the firmware |

The wiring follows MAME's driver (BSD-3-Clause) and the MiSTer core (modified BSD); the raster's timing is Emu80's
(GPL-3.0-or-later). No code was taken from any of them.
