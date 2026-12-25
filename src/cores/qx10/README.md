<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Epson QX-10 and QX-16

The Epson QX-10 (core id `qx10`): a Z80A with 256K, a uPD7220 with a monochrome or a colour card, two drives behind a
uPD765A and a DMA controller, and the HASCI keyboard. The QX-16 adds an 8088, 256K more, drives of 80 tracks, a second
video board for MS-DOS and a hard disk.

- `qx10.cpp`: the machine and its factory.
- `graphics.{h,cpp}`: the two video cards on the shared uPD7220.
- `card8088.h`: the QX-16's 8088, which has the memory and the ports to itself while it runs.
- `icrt.{h,cpp}`: its video emulation board, a 6845 with 16K where IBM's two cards are.
- `keyboard.{h,cpp}`: the HASCI keyboard, a computer of its own that runs its real ROM, and the on-screen keyboard.
- `tests/`: needs the local ROMs and disks, and is skipped without them.

What it shares with the other portable CP/M machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings,
media, firmware and open items are in [`docs/qx10.md`](../../../docs/qx10.md). Parts are ported from MAME
(BSD-3-Clause); see `THIRD-PARTY-NOTICES.md`.
