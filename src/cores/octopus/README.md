<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# LSI Octopus

LSI Computers' business machine of 1984 (core id `octopus`), with an 8088 and a Z80 on one bus.

- `octopus.cpp`: the processors, the ports and the factory.
- `video.{h,cpp}`: the display's memories, its letters and its picture. The SCN2674 is in `devices/video/scn2674`.
- `keyboard.{h,cpp}`: the keyboard, which has its own processor and sends the keys' numbers.
- `tests/`: needs the local ROM and disks, and is skipped without them. `tests/roms/octopus` needs neither.

The design, settings, media, firmware and open items are in [`docs/octopus.md`](../../../docs/octopus.md). Parts are ported from
MAME (BSD-3-Clause); see `THIRD-PARTY-NOTICES.md`.
