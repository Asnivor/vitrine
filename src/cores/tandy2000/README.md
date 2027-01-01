<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Tandy 2000

Tandy's MS-DOS computer of 1983 with an 80186 (core id `tandy2000`), which isn't compatible with the IBM PC.

- `tandy2000.{h,cpp}`: the board, the keyboard's bytes, the clock board's answers and the factory.
- `tandy2000.{h,cpp}`: the 8255 printer data, strobe and status lines.
- `video.{h,cpp}`: the CRT9007's registers and the picture: text, or the graphics board's three planes.
- `tests/`: needs the local ROMs and disks, and is skipped without them.

The keyboard's rows and codes are the Tandy 1000's, from `cores/ibmpc/keyboard_layouts.h`. The design, settings, media,
firmware and open items are in [`docs/tandy2000.md`](../../../docs/tandy2000.md). The ports and the wiring are ported from
MAME (BSD-3-Clause); see `THIRD-PARTY-NOTICES.md`.
