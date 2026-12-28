<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Vectrex

`vectrex.cpp` is the console, `beam.h` its analogue board, `controls.h` the panels and the light pen and `imager.h` the 3D Imager. What it
does, how it was checked and what is open is in [`docs/vectrex.md`](../../../docs/vectrex.md).

The tube's face is `src/devices/video/vector_screen/`, the 6522 `src/devices/io/via6522/` and the sound chip
`src/devices/sound/ay3891x/`. `tests/` has `[vectrex]`, partly with real cartridges, which are local.
