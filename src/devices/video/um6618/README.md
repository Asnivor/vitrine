<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# UM6618

UMC's picture chip in Funtech's Super A'Can (1995): four tilemaps, a layer that turns and zooms, 128 sprites that zoom,
two windows, 256 colours of 32768.

- `um6618.h`, `um6618.cpp`: the class `Um6618`. The machine tells it where the beam is (`begin_line`) and gives the
  68000 its registers, colours and 128K of memory. A line is drawn when it begins.
- `tests/um6618_tests.cpp`: each kind of layer, the sprites' scales and the mixer, tag `[um6618]`.

## Origin

Ported from Funacan (github.com/grgoruzicanin/funacan-libretro) at commit 7517ca0727, `src/video/ppu.{h,cpp}`,
GPL-3.0-or-later. Its documents (`docs/accuracy.md`) say what of it was seen on consoles: the wrapping of sprites at 512
dots, the windows' adding and the fifth layer's scenes in The Son of Evil were compared with recordings. The rest is
what the twelve games need. No data sheet of the chip is known.

## What isn't known

- When in a line the chip reads its registers and its memory. Here it is at the line's start.
- How many sprites a line can have. There is no limit here.
- Interlace. Boom Zoo sets a bit that may ask for it.
