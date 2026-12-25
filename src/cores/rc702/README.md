<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# RC702 Piccolo

Regnecentralen's RC702 and RC703 (core id `rc702`), Danish CP/M machines.

- `rc702.cpp`: the machine and the factory.
- `keyboard.{h,cpp}`: the keyboard, which makes its own characters.
- `tests/`: needs the local ROMs and disks, and is skipped without them.

What it shares with the other CP/M machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings, media,
firmware and open items are in [`docs/rc702.md`](../../../docs/rc702.md). Parts are ported from MAME (BSD-3-Clause); see
`THIRD-PARTY-NOTICES.md`.
