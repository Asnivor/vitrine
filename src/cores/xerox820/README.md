<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Xerox 820

The Xerox 820 and 820-II and the Ferguson Big Board (core id `xerox820`): a Z80 with 64K, an 80-column screen and two
disk drives.

- `xerox820.cpp`: the machine, the three boards and the factory; `models.h`: what tells them apart.
- `keyboard.{h,cpp}`: Xerox's keyboard, a computer of its own that runs its real ROM. The Big Board has the ASCII
  keyboard of `cores/shared/terminal_keyboard.h`.
- `tests/`: needs the local ROMs and disks, and is skipped without them.

What it shares with the other CP/M machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings, media,
firmware and open items are in [`docs/xerox820.md`](../../../docs/xerox820.md). Parts are ported from MAME
(BSD-3-Clause); see `THIRD-PARTY-NOTICES.md`.
