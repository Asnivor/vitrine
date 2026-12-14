# ZX81 Larken disk system — progress log

## 2026-12-14

- Read the briefs, `docs/zx81.md`, the core (`src/cores/zx81/`) and the Larken manual
  (`tools/newcores/ref/zx81/larken-disk-drive-controller.txt`). Confirmed `larken81.rom` SHA-1
  `94320d9a265730a74de8f360d2cb66a4c851c45d`, 2,048 bytes.
- Disassembled `larken81.rom` (base &3800) and found the hardware interface: memory-mapped LDOS ROM
  &3800-&3FFF and RAM buffer &3000-&37FF; I/O ports &41, &43, &45, &49 (low-byte decode, because
  `OUT (n),A` puts A on the high address byte). Port &45 is the drive latch (manual: port 69, bit 0
  step pulse, bit 1 direction, bit 2 side, bit 3 motor, bit 4 write enable); &43 status (bit 0
  write protect, bit 1 track window/busy, bit 3 track 0, bit 4 ready); &49 data byte; &41 written
  0x03 then 0x14 before each 1,984-byte track transfer and read for data-ready bits 0/1. Not a
  WD-family FDC: the ROM bit-bangs the stepper and seeks cylinder = track>>1 with side = track&1
  (Settrk &39BA, Nexttrk &39AB). Port &57 (87, the manual's drive select through the outport
  routine at &3FF6) selects drive 1 (0) or drive 2 (2).
- Next: implement `zx81_disk.{h,cpp}` (raw 80-track image `.lark`, controller model, directory
  parser), wire it into the core, add sync setting/firmware/slots/state, then tests and the
  LDOS FORMAT/SAVE/DIRECTORY/LOAD session.
- Implemented the shared core components in `src/cores/zx81/zx81_disk.{h,cpp}`: `.lark` raw
  image (80 tracks x 1,984 bytes), directory parser, `LarkenDisk` write tracking/savestate and the
  `LarkenController` port model. Wired into `zx81.cpp`: sync setting `disk=none|larken`, the 2K
  LDOS ROM at &3800-&3FFF and 2K buffer at &3000-&37FF, firmware declarations `zx81.larken`
  (94320d9a...) and `zx81.rom_larken` (zx81a/b), two disk slots (`disk`, `disk2`, extension `lark`),
  DriveActivity/DriveLight/DiskInfo, MediaBay write-back and savestate writes.
- Found that LDOS calls ROM entry points &0F23/&0F2B that only have the intended FAST/SLOW code in
  the second and third ZX81 ROM editions (and TS1500); with the first-edition `zx81.rom` it enters
  the middle of `SET 6,(IY+3B)` and fails. The Larken setting therefore requests `zx81.rom_larken`
  (known dumps zx81a.rom and zx81b.rom).
- Added `src/cores/zx81/tests/zx81_disk_tests.cpp` (controller/catalogue unit test, LDOS
  FORMAT, SAVE/DIRECTORY/LOAD/RUN, savestate/determinism) and registered it in `tests/CMakeLists.txt`.
  Built `vitrine_tests`; `vitrine_tests.exe "[zx81]"` -> 562 assertions in 9 cases, all passed
  (45 s in the MSVC debug build).
- Added the `.lark` catalogue branch to `vitrine-cli disk-info` and built `vitrine_cli`.
- Next: drive an LDOS session in `vitrine-cli run --script` to capture PNGs of the LDOS screen,
  DIRECTORY and the loaded BASIC program's output, check the PNGs, and record the hardware findings
  and decisions in `docs/zx81.md` and `docs/open-items.md`.
- Verified the CLI and pictures: a Lua script (`build/scratch/zx81_larken_demo.lua`) drove
  `vitrine-cli run --core zx81 --sync disk=larken ...` through a BASIC program, LDOS FORMAT, SAVE
  "TEST.B1", DIRECTORY, EXIT, Power, LOAD "TEST.B1" and RUN; it printed "loaded program printed
  12". Looked at the dumped PNGs: LDOS prompt with `*FORMAT`, the directory screen (`LDOS`,
  `*DIRECTORY`, `DIRECTORY LIST`, `TEST.B1 001`, `FREE BLOCKS 078`) and the RUN screen (`12`,
  report `0/10`).
- Saved a real `.lark` from LDOS SAVE and ran `vitrine-cli disk-info`: geometry 40 cylinders, 2
  sides; Larken LDOS; free 78 tracks; `TEST.B1 930 1 block`.
- Final checks: `vitrine_tests.exe "[zx81]"` -> 564 assertions in 9 cases, all passed;
  `vitrine_tests.exe "[allcores]"` -> 1,551 assertions in 1 case, all passed; ctest `-R "ZX81"`
  10/10 passed; `vitrine-cli run --core zx81 --frames 300` completed. The full 1,340-test ctest
  run was started but not finished within the 10-minute command limit; no failing test was seen
  before it was stopped (203 tests had passed).
- Updated `docs/zx81.md` (hardware as emulated with ROM evidence, firmware, media, tests,
  decisions, open items), `docs/open-items.md` (Larken moved to Working) and `docs/README.md`.
