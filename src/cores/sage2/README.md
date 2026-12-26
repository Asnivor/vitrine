<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sage II

The `sage2` core: Sage Computer Technology's 68000 machine of 1982 in one file, `sage2.cpp`. It is built from the
68000 (the core's own copy of Moira), two 8253s, an 8259, two 8251s, two 8255s (`devices/io`), the uPD765 on a
`Upd765Station`, and the ASCII terminal (`devices/terminal/ascii_terminal`) with the shared terminal keyboard.

The memory map, the ports' bits and the interrupt wiring follow MAME's `src/mame/sage/sage2.cpp` (BSD-3-Clause, Curt
Coder). See `docs/sage2.md`.
