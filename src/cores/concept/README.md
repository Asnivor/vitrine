<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Corvus Concept

The `concept` core: Corvus Systems' 68000 workstation of 1982.

- `concept.cpp`: the board (the core's own copy of Moira, the 6522, three 6551s, the MM58174 clock, the picture, the
  speaker) and the 8-inch floppy controller card in slot 4, a WD1793 on a `DiskStation`.
- `keyboard.h`, `keyboard.cpp`: the keyboard of 91 keys, which sends a byte as each key goes down or comes up.

The memory map, the I/O decoding and the wiring follow MAME's `src/mame/concept/concept.cpp` and `concept_m.cpp`
(GPL-2.0-or-later, Raphael Nabet, Brett Wyer), the floppy card `src/devices/bus/a2bus/corvfdc01.cpp` (BSD-3-Clause,
R. Belmont), and the keyboard's matrix `src/mame/concept/concept_kbd.cpp` (BSD-3-Clause, AJR). The C++ namespace is
`corvus`, since `concept` is a word of the language. See `docs/concept.md`.
