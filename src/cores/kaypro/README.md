<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Kaypro

The Kaypro II, 4, 10, 2X and 1 (core id `kaypro`): a Z80 with 64K, an 80-column screen, and two drives or one and a hard
disk.

- `kaypro.cpp`: the machine, its two boards and its factory.
- `keyboard.{h,cpp}`: the keyboard, a computer of its own that runs its real ROM, and the on-screen keyboard.
- `tests/`: needs the local ROMs and disks, and is skipped without them.

What it shares with the other portable CP/M machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings, media,
firmware and open items are in [`docs/kaypro.md`](../../../docs/kaypro.md). Parts are ported from MAME (BSD-3-Clause); see
`THIRD-PARTY-NOTICES.md`.
