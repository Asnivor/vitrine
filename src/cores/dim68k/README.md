<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Micro Craft Dimension 68000

The `dim68k` core.

- `dim68k.cpp`: the board: the 68000 (the core's own copy of Moira), a 6845 as a `TextCrtc`, the MC68681
  (`devices/io/mc68681`), the uPD765 on a `Upd765Station`, and the speaker.
- `keyboard.h`, `keyboard.cpp`: the keyboard's 84 keys and its 8048 (`devices/cpu/mcs48`), which runs its own program.

The memory map, the ports and the video control's bits follow MAME's `src/mame/microcraft/dim68k.cpp` (BSD-3-Clause,
R. Belmont), the keyboard's wiring and matrix `dim68k_kbd.cpp` (BSD-3-Clause, AJR). See `docs/dim68k.md`.
