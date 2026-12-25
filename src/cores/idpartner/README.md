<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Iskra Delta Partner

The Partner WF/G and 2F/G (core id `idpartner`), Yugoslav computers for CP/M Plus.

- `idpartner.cpp`: the processor's board, the hard disk's card and the factory.
- `graphics_card.{h,cpp}`: the card with the text and the graphics processor, and the picture they make together.
- `keyboard.{h,cpp}`: the keyboard, which makes its own characters and has the beeper.
- `tests/`: needs the local ROMs and the hard disk, and is skipped without them.

What it shares with the other CP/M machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings, media,
firmware and open items are in [`docs/idpartner.md`](../../../docs/idpartner.md). Parts are ported from MAME (BSD-3-Clause);
see `THIRD-PARTY-NOTICES.md`.
