<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Visual 1050

The Visual 1050 (core id `v1050`), a CP/M Plus machine with a second processor for its display.

- `v1050.cpp`: the Z80's half of the machine, and the factory.
- `display.{h,cpp}`: the 6502's half, which draws the picture.
- `handshake.h`: the two 8255s between them.
- `keyboard.{h,cpp}`: the keyboard's codes.
- `tests/`: needs the local ROMs and disks, and is skipped without them.

What it shares with the other CP/M machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings, media,
firmware and open items are in [`docs/visual1050.md`](../../../docs/visual1050.md). Parts are ported from MAME
(BSD-3-Clause); see `THIRD-PARTY-NOTICES.md`.
