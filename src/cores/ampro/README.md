<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Ampro Little Board

Ampro's CP/M computers on a board the size of a disk drive (core id `ampro`): the Little Board and the Little Board/Plus.

- `ampro.{h,cpp}`: the board and the factory.
- `tests/`: needs the local ROMs and disks, and is skipped without them.

The terminal is `devices/terminal/ascii_terminal` with `cores/shared/terminal_keyboard.h`. What it shares with the other CP/M
machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings, media, firmware and open items are in
[`docs/ampro.md`](../../../docs/ampro.md). The port map is ported from MAME (BSD-3-Clause); see `THIRD-PARTY-NOTICES.md`.
