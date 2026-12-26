<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NCR Decision Mate V

NCR's desktop computer of 1983 (core id `dmv`): a Z80A for CP/M-80, and an 8088 in a module for CP/M-86 and MS-DOS.

- `dmv.{h,cpp}`: the main board, the slots' memory and the factory.
- `video.{h,cpp}`: the uPD7220 and its memory, monochrome or in colour.
- `keyboard.{h,cpp}`: the keyboard's 8741 and the main board's, each running its own ROM, and the keys' places.
- `card8088.h`: the K230 module's 8088.
- `tests/`: needs the local ROMs and disks, and is skipped without them.

What it shares with the other CP/M machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings, media, firmware and
open items are in [`docs/dmv.md`](../../../docs/dmv.md). The ports, the status bits and the keyboard's matrix are ported from MAME
(BSD-3-Clause); see `THIRD-PARTY-NOTICES.md`.
