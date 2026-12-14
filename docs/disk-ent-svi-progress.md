<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Disk work: Enterprise EXDOS and Spectravideo disk software (2026-12-14)

Branch `ds/disk-ent-svi`. The Enterprise half comes first, then the Spectravideo's.

## Enterprise: the EXDOS hang

- Found the cause of the EXOS start hang. EXOS's video-interrupt chain calls EXDOS's 50 Hz handler every
  frame; with the card's control/status register at &18 missing, our core sent EXDOS's control writes to
  the WD1770 command register and returned the FDC status for &18 reads, so EXDOS's handler never finished
  and the ISR took the whole frame. Implemented the &18 register as MAME's `ep64_exdos_device` does
  (write: drive select 0-3, side bit 4, `_DDEN` bit 5, disk-change reset bit 6, IN USE bit 7; read: INTRQ
  bit 1, DCHG bit 6, DRQ bit 7) and split the ports: 0x10-0x17 WD1770 (A0-A1 register, A2 ignored),
  0x18-0x1F the control/status latch (A3 selects), both on the card's 0x10-0x1F block.
  Command: extended `src/cores/enterprise/enterprise.cpp`, built `vitrine_cli`.
- Added EXDOS 1.3 (32 KB, TOSEC-2025 Disk Controller v1.3, SHA-1
  31c8be089526aa8aa019c380cdf51ddd3ee76454) as `enterprise.exdos13`, mapped at pages &20-&21; the
  existing 16 KB EX-DOS EPROM stays as `enterprise.exdos`. Both work. Copied the 32 KB ROM to
  `tests/data/local/firmware/enterprise/ep64_exdos13.rom` (local only, untracked) so tests resolve it.
- Set the WD1770 variants (`fdc_.set_1770(true)`), reset the drive selection to none and double density
  on power-on/reset.
- Found the next blocker: the FDC was clocked once per frame at frame end, so a CPU polling loop saw no
  progress until the frame ended and the FDC streamed a whole sector at once (Lost Data, E5 bytes).
  Clocked the FDC with the CPU every 16 T-states alongside Dave. IS-DOS 1.0 then boots from the
  `ep64_flop/isdos.zip` image, `DIR` lists the 12 files, `CHKDSK` runs and reports 713K/159K/552K free,
  and `COPY EXDOS.INI TEST.INI` writes a file (`DIR` shows 13 files, 551K free). `:DIR` works at the
  IS-DOS prompt too.
- Wrote an Enterprise 720K raw writer for `MediaBay::written` (the shared `.img` writer is MGT's
  10-sector layout): decodes 80 x 2 x 9 x 512 sectors back to a 737280-byte image.
- Next: tests in `enterprise_tests.cpp`, doc/open-items updates, EXDOS default decision (off: optional
  card, not shipped), then the Spectravideo half.
- Fixed the Reset button too: Nick::reset left the list pointer at 0, so EXOS's warm start (which skips
  re-writing the display list) got no VINT and hung at &D605; reset now starts from the LPL/LPH reload
  address (0 on a cold boot). Reset from the Word Processor resumes the WP; from IS-DOS it returns to the
  A> prompt.
- Added tests to `src/cores/enterprise/tests/enterprise_tests.cpp`: EXDOS starts with and without a disk
  and lists the IS-DOS image (`:DIR`); IS-DOS runs CHKDSK, `COPY EXDOS.INI TEST.INI` writes back through
  `MediaBay::written`, the file survives a reset and DIR shows 13 files / 551K free; a run with EXDOS and
  the disk is deterministic and its state replays. `[enterprise]` 154 assertions in 8 cases pass (90 s);
  `[nick]` and `[dave]` pass. Next: docs/open-items, then Spectravideo.

## Spectravideo: Disk BASIC and CP/M

- Read `docs/svi.md`, `src/cores/svi/disk.cpp`, MAME's `slot_sv801.cpp` and `svi_dsk.cpp`, and the local
  SVI-902 Disk BASIC guide. The SV-801 and WD1793 were already there; the media were missing.
- Booted the real media with `model=328, disk_drives=1`, disk in slot 2: `diskbas.zip` boots Disk BASIC 1.0
  (`Disk version 1.0 by Microsoft corp. 324K version. Ok`), `files` lists its files, `load "1:demo1"` /
  `run` draw DEMO1's picture, `save "1:test"` writes TEST (survives Reset and shows in `files`). `cpm222ss.zip`
  boots CP/M 2.22 (`A>`), `dir` lists A:, `stat` runs (`A: R/W, Space: 37k`), `save 1 test.com` writes TEST.COM,
  and a fresh boot from the written image lists it. `cpm224ds.zip` and (after adding an `.imd` reader)
  `cpm224dd.zip` boot CP/M 2.24. `zcpr3.zip` loads its boot code to &D500 but stays black (documented open).
- Added `svi_dsk_from_imd` to `src/cores/svi/disk.cpp` (IMD header, track records, sector maps, normal and
  compressed sectors; converted to the 40-track SVI sector layout) and accepted `imd` in the disk slots.
  `reset_machine()` now resets the SV-801 too. Kept the MFM track 0 compromise (the shared WD1793 decodes MFM
  only; the loader lays track 0 as MFM), documented in `docs/svi.md`; the density pin is ignored as before.
- Added three `[svi][disk][local]` tests to `src/cores/svi/tests/svi_tests.cpp` (Disk BASIC boot/files/save/
  Reset/DEMO1; CP/M 2.22 boot/dir/stat/save/write-back/fresh boot; CP/M 2.24 from .dsk and .imd). Built
  `vitrine_tests`, ran them individually: all passed (13.8 s, 14.8 s, 10.8 s).
- Updated `docs/enterprise.md`, `docs/svi.md`, `docs/open-items.md`. Next: cleanup of scratch files, full
  `[enterprise]`/`[svi]`/`[allcores]`/`ctest` runs and the report.
- Final checks: `[enterprise]` 154 assertions in 8 cases passed (90 s); `[svi]` 4645 assertions in 11 cases
  passed (67 s); `[allcores]` 1551 assertions passed; `[nick]` 16/3, `[dave]` 1140/15, `[svi_cas]` 12/3 passed.
  The 19 Enterprise+SVI tests ran through CTest (`-R "Enterprise:|SVI:" -j 3`): 19/19 passed in 58 s. A full
  CTest run was started (`-j 3`) and had passed 318 of 1342 tests with no failures after ~20 minutes; it was
  stopped by its PID for time (the suite takes well over an hour here) and its scratch output removed.
- Cleaned all scratch scripts, screenshots and extracted media from the worktree; added the local-only
  32 KB EXDOS 1.3 ROM as `tests/data/local/firmware/enterprise/ep64_exdos13.rom` (new file, not committed).
