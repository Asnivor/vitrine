# Disk support for the Exidy Sorcerer core — progress log

2026-12-14
- Read the binding briefs, `docs/sorcerer.md`, `docs/open-items.md`, the MAME `sorcererd` driver, `micropolis.cpp`
  and `sorc_dsk.cpp`, and the local CP/M disks. The CP/M disks are 332,640 bytes: 77 tracks x 16 sectors of 270
  bytes (0xFF marker, track, sector, ten zeroes, 256 data bytes, one checksum byte).
- Disassembled `diskboot.dat` (&BC00) and the boot sector of `cpm disk1.dsk`; verified the boot ROM copies itself
  to low RAM, selects the Micropolis controller at &BE00, reads sector 0 twice, loads CP/M at &9400..&B2FF and
  jumps to &A900. Disassembled the CP/M BIOS's Micropolis routines: read/write protocol, checksum, and the
  sector-status/command registers at &BE00-&BE03.
- Next: add the shared Sorcerer image format, the Micropolis controller device, and wire them into the core.

2026-12-14 (continued)
- Added the shared Sorcerer format `src/devices/storage/floppy/formats/sorcerer/` (332,640-byte layout, FM
  sectors, checksum, write-back, README, tests) and hooked it into `load_disk_image`/`is_known_disk_image` and the
  CP/M catalogue reader in `analysis/disk_info.cpp`. `vitrine-cli disk-info cpm.zip`: 77 cylinders, 1 side, CP/M,
  16 sectors of 256 bytes, 36 files, 36K free.
- Added `micropolis.{h,cpp}` and the disk setting, boot ROM at &BC00-&BFFF, RAM top &BBFF, disk media slots,
  `MediaBay::written`, savestate writes, `DriveActivity`, `DriveLight`, `DiskInfo`; added the video/disk unit's
  FD1793 on ports &28-&2B/&2C with its WAIT generator and two media slots. Build passed.
- Added Sorcerer tests: CP/M boot (`GO BC00`), DIR, SAVE/write-back/readback after reset, MAZE running, disk
  determinism/savestates, written disk in savestate, video/disk unit fitted. `vitrine_tests.exe "[sorcerer]"`:
  14 cases, 2027 assertions, pass; `"[sorcerer-format]"`: 3 cases, 7 assertions, pass.
- Dumped and looked at a MAZE frame with the Lua-driven `vitrine-cli` (`--dump`): title and maze drawn.
- Next: notice/licence/doc updates, then [allcores], shared device tests and the full ctest suite.
- Ran the shared floppy tests: `vitrine_tests.exe "[floppy]"` (114 cases, 1,618,137 assertions), `"[diskinfo]"` (4
  cases, 52 assertions), `"[wd1771],[wd1772],[wd1793],[disk2],[apple-disk]"` (42 cases, 1,267,221 assertions) and
  `"[allcores]"` (1,551 assertions): all pass.
- `ctest --test-dir build/win-msvc-debug -R "Sorcerer|sorcerer"`: 17/17 pass. The whole 1,344-test ctest suite was
  started twice; it is far longer than the tool's 10-minute limit under the shared machine (11/1344 after 2.5 min,
  no failures) and was stopped by its PID; the targeted suites above were run directly instead.
- `vitrine-cli run ... --dump` with a Lua script typed `GO BC00`, `MAZE`, `0` and dumped the frames; the final PNG
  was opened and shows the title `*** The Amazing Maze *** by Brian Wyvill. Time:` and the maze.
- Docs, `docs/open-items.md`, `docs/README.md`, `THIRD-PARTY-NOTICES.md` and
  `licenses/MAME-sorcerer-GPL-2.0-or-later.txt` updated. Build green; ready for review.
