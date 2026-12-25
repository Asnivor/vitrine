<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Zorba

The Zorba (core id `zorba`), a portable computer for CP/M: a Z80 with 64K, an 8275 whose characters come from that
memory by DMA, and two disk drives.

- `zorba.cpp`: the machine and the factory.
- `keyboard.{h,cpp}`: the keyboard, with the codes from its own microcontroller's tables.
- `tests/`: needs the local ROMs and disks, and is skipped without them.

What it shares with the other CP/M machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings, media,
firmware and open items are in [`docs/zorba.md`](../../../docs/zorba.md). Parts are ported from MAME (BSD-3-Clause); see
`THIRD-PARTY-NOTICES.md`.
