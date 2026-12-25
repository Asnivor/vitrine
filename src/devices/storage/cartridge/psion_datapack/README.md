<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Psion Datapaks

The memory packs of the Psion Organisers (`src/cores/psion2`): the `.opk` and `.op1` files, and the pack itself behind its
counters. Vitrine's own, written from chapters 3 and 9 of Psion's *Organiser II technical reference manual*.

- `PsionDatapack::from_file()` reads "OPK", three bytes of length and the pack's contents; `to_file()` writes the same.
  An `.op1` file is an Organiser I pack: its first byte is 3 if
  it has pages, as the loaders in Psion's own packs take it, and anything else if it is counted through in one line.
- Linear packs of 8K and 16K, paged ones from 32K, and segmented ones from 128K; EPROMs, whose bits can only be cleared
  and only with 21 volts, and RAM.
- `psion_programs.h`: whether a pack puts itself into the machine's menu, and which of its OPL programs is the main one, for
  Vitrine to start.
- Not modelled: flash packs' commands (they read as EPROMs do), the time a byte takes to program, and the erasing of an
  EPROM under ultraviolet light: make a new one.
- Tests: `tests/psion_datapack_tests.cpp`, tag `[psion_datapack]`.
