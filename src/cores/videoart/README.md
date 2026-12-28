<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Video Art

`videoart.cpp` is the whole console: the processor's ports, LJN's chip with the picture's memory, the stick, the slider and the buttons. The processor is
`devices/cpu/m6805`, the drawing chip `devices/video/ef9367`. How it is wired and its colours come from MAME (BSD-3-Clause), see
`THIRD-PARTY-NOTICES.md`. What it does, how it was checked and what is open is in [`docs/videoart.md`](../../../docs/videoart.md). `tests/` has
`[videoart]`, with the real ROM and cartridges, which are local.
