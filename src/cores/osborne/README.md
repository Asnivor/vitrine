<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Osborne

The Osborne 1 (core id `osborne`): a Z80A at 4 MHz with 64K, ROM and devices switched in by I/O accesses, a 52-column
picture on a page of 128, and two single-sided drives behind a WD1793. Its model `executive` is the Osborne Executive:
128K in banks, devices on I/O ports and 80 columns with characters in RAM. `vixen` is the Osborne 4 Vixen.

- `osborne.cpp`: the Osborne 1 and the factory.
- `executive.{h,cpp}`: the Executive.
- `vixen.{h,cpp}`: the Vixen, with the picture's memory under its ROM, and most devices behind two 8155s.
- `phosphor.h`: the screens' colours.
- `keyboard.{h,cpp}`: the matrices and the on-screen keyboards.
- `tests/`: needs the local ROMs and disks, and is skipped without them.

What it shares with the other portable CP/M machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings,
media, firmware and open items are in [`docs/osborne.md`](../../../docs/osborne.md). Parts are ported from MAME
(BSD-3-Clause); see `THIRD-PARTY-NOTICES.md`.
