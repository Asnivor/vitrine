<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Bondwell 2, 12 and 14

Three portable computers for CP/M (core id `bondwell`): the 12 and the 14, with an amber screen and two drives, and the 2,
a laptop.

- `bondwell.cpp`: the models, settings, parts and firmware.
- `bondwell14.cpp`: the 12 and the 14; `keyboard14.cpp`: their keyboard and its encoder.
- `bondwell2.cpp`: the 2; `keyboard2.cpp`: its keyboard.
- `roms.cpp`: a ROM that the machine can't do without.
- `tests/`: needs the local ROMs and disks, and is skipped without them.

What they share with the other CP/M machines is in [`src/cores/cpm`](../cpm/README.md). The design, settings, media,
firmware and open items are in [`docs/bondwell.md`](../../../docs/bondwell.md). Parts are ported from MAME (BSD-3-Clause);
see `THIRD-PARTY-NOTICES.md`.
