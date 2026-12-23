<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# FM Towns: progress log

Working notes, so that the work can be taken up again. What lasts moves to [fmtowns.md](fmtowns.md) at the end.

- Devices written: `io/upd71071`, `io/msm58321`, `sound/rf5c68`, `sound/ym2612`. `wd1793` got `set_rates` and `unreadable`.
- Taken from `cl/pc98` unchanged (e1f17b0): `io/i8251`, `io/i8253`, `floppy/formats/{pc98,d88,x68000}`, and from its working
  tree the move of the CD bundle to `storage/optical/cd_image`.
- Core files written: clock, sprites, video, cd_drive, keyboard, gamepads, hard_disk_image, disks, scsi, model, firmware,
  board, processor, fmtowns.
- References: Tsugaru 778cfd6 (BSD-3-Clause) and MAME `src/mame/fujitsu` in the scratchpad.
- Next: build, boot model 1/2, TownsOS, games; then UX, Marty, HR; then cards, bezel, on-screen keyboard, shelf, docs.
