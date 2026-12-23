<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MSX turbo R, PC-6601 and PC-88VA: progress

Working notes for branch `cl/msx-nec`; to be removed when it merges.

1. PC-6601 and PC-6601SR in `pc6001`: written (internal drives, speech, calendar), first build asked for. To check:
   `FORMAT`, save and load, `TALK`, `TIME$`, screen modes, sound.
2. MSX turbo R in `msx` (FSA1ST, FSA1GT): written (`src/cores/msx/turbor.*`, the R800, the YM2413), build asked for.
   To check: BASIC, DOS, games, sound, PAUSE, built-in programs, the GT's MIDI, speed.
3. PC-88VA as its own core `pc88va` (`src/cores/pc88va`): first version written from MAME's driver and the ROMs, build
   asked for. To check: the start, BASIC, games of `tests/data/local/pc88/va-sl/extracted`, sound, disks, the VA.
   To write: `docs/pc88va.md`, its README, more tests. The Z80 of the V1 and V2 modes isn't there.
