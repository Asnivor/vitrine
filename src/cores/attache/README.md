<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Otrona Attache

The Otrona Attache (core id `attache`), a small portable computer for CP/M with graphics and a sound chip.

- `attache.cpp`: the machine and the factory.
- `keyboard.{h,cpp}`: the keyboard and the line it sends its keys on.
- `tests/`: needs the local ROMs and disk, and is skipped without them.

What it shares with the other CP/M machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings, media,
firmware and open items are in [`docs/attache.md`](../../../docs/attache.md). Parts are ported from MAME (BSD-3-Clause);
see `THIRD-PARTY-NOTICES.md`.
