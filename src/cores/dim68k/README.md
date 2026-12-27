<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Micro Craft Dimension 68000

The `dim68k` core in one file, `dim68k.cpp`: the 68000 (the core's own copy of Moira), a 6845 as a `TextCrtc`, the
MC68681 (`devices/io/mc68681`), the uPD765 on a `Upd765Station`, the speaker, and the keyboard as a `TerminalKeyboard`
whose characters are sent as the machine's own keyboard sends them.

The memory map, the ports and the video control's bits follow MAME's `src/mame/microcraft/dim68k.cpp` (BSD-3-Clause,
R. Belmont). See `docs/dim68k.md`.
