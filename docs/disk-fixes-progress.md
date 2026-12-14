# Disk fixes progress (branch ds/disk-fixes)

## 1. VTech disk write-back — done 2026-12-14
- Added flux write capture/splice and FM sector decoding to `src/cores/vtech/disk.*` (mirrors MAME `floppy.cpp` +
  `vt_dsk.cpp` `flux_to_image`), with `DiskImage::sync_writes` for savestates.
- `MediaBay::written` now returns the changed `.dsk`; savestates sync every queued disk's written tracks.
- Test `VTech: VZ DOS saves a program to disk and writes it back (local)` types a program, `SAVE "TEST"`, checks
  `DIR`, reloads the written image in a fresh machine (`LOAD`/`LIST`), and checks savestate keep/undo.
- Check: `vitrine_tests.exe "[vtech]"` -> 14 cases, 340 assertions, all passed (exit 0).
- Next: TI-99/4A double density (BwG).

## 2. TI-99/4A double density (BwG) — done 2026-12-14
- Added `disk_card` sync setting (TI/BwG/CorComp), 4-drive support, generalized TI disk decode
  to double density (16/18-sector MFM, 40/80 tracks, single/double sided) and MFM write-back.
- Implemented the SNUG BwG: 32K banked DSR ROM (CRU bits 11/15 page, 14 RTC, 13 RAM page),
  2K buffer RAM, MM58274C register file with 1 Hz tick, HC259 CRU latches, WD1773 at 3 MHz
  timing, four drives, wait-state trap. Shared `Wd1772` gained `set_external_motor` and
  `set_force_ready`; BwG motor is the CRU bit 1 one-shot and its status bit 7/5 follow it.
- Check: `vitrine_tests.exe "[ti99]"` -> 11 cases, 132 assertions, all passed.
- Tests: BwG double-density cSHELL99 System `DSK1.LOAD` boots and runs cSHELL99; BwG
  single-density 13 Extended Basic Games loads the DISKETTE MENU; BwG determinism passes.
- CorComp card declared and register model stubbed; not validated yet (time permitting).
- Next: Colour Genie real disks.

## 3. Colour Genie real disks — done 2026-12-14
- Media slots accept `.cgd` and `.td0`. Added a `.cgd` reader in `src/cores/cgenie/disk.cpp`: 80-byte header
  (tracks, sides, 18 sectors, 256 bytes), four reserved sectors, sectors track by track (cylinder-major, side 0
  then 1) in sector-ID order, MFM gap 3 = 21, deleted DAM on the directory track; trailing padding ignored.
- `.td0` uses the shared TD0 reader unchanged. DOS command `CMD "I"` lists the catalogue; `RUN "name/BAS"`
  loads a BASIC program from the disk.
- Tests added in `src/cores/cgenie/tests/cgenie_tests.cpp`: `.cgd` BAS-Voll lists and runs *JUMP!* (32K, checks
  title/instructions and non-black pixels); `.td0` Utilities lists and runs *SOUND* (checks Sound Editor).
  Picture looked at: `build/cgenie-game.png` shows magenta "JUMP!" title, "by Steffen Gehring", player sprite and
  instructions on black.
- Check: `vitrine_tests.exe "[cgenie]"` -> 15 cases, 7,143 assertions, all passed (exit 0).
- Limitation: four double-sided `.cgd` files (header 80/81 tracks, 2 sides) are parsed by the loader but the
  DOS default drive 0 format gives DISK:17 Error when listing; recorded in `docs/cgenie.md` open items.
- Docs: `docs/cgenie.md`, `docs/open-items.md` updated. Next: Einstein blank-screen games and write-back.

## 4. Einstein blank-screen games and write-back — done 2026-12-14
- Traced formerly blank TOSEC 2025 games (Chuckie Egg, Alice and the March Hare) against MAME's `einstein_io`
  map: the core decoded I/O with only bits A3-A5, so ports with A6/A7 set (the MOS boot code writes &48/&49)
  aliased onto the VDP; &60 was written to every VDP register and the screen went blank.
- Fixed `src/cores/einstein/einstein.cpp` `in`/`out` to MAME's exact mirrors: A3-A7 blocks, A2-A0 mirrors,
  upper address byte ignored, unmapped ports ignored/&FF. After the fix Starquake still shows its title, Chuckie
  Egg and Disco Dan reach XtalDOS and run to their title screens; Alice reaches XtalDOS (its files are marked
  deleted in TOSEC, so it says No File).
- Added tests for Chuckie Egg + Disco Dan and a BBC BASIC `SAVE "TEST"` write-back test (writes `10 PRINT 123`,
  checks `MediaBay::written` returns an extended DSK, reloads it in a fresh Einstein and runs it).
- Pictures looked at: Starquake, Chuckie Egg (title + high-score table), Disco Dan title, BBC BASIC SAVE and
  reload screens (the reload printed `123`).
- Check: `vitrine_tests.exe "[einstein]"` -> 11 cases, 181 assertions, all passed (exit 0).
- Docs: `docs/einstein.md`, `docs/open-items.md` updated.
