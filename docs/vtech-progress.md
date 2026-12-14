# VTech core — progress log

- 2026-12-14 06:17 — Read the brief, `CLAUDE.md`, `docs/code-style.md`, `docs/licensing.md`, the Dragon and MSX
  cores, the shared MC6847/tape/floppy APIs, MAME's `vtech1.cpp`, `vt_cas.cpp`, `vt_dsk.cpp`, `floppy.cpp`,
  `memory.cpp`, `joystick.cpp`, and the VZ-200/VZ-300 Technical Reference Manuals. Checked the local firmware
  SHA-1s and the media counts. Next: the machine.
- 06:32 — Wrote `keyboard.h/.cpp` (the 45 keys and the physical OSK rows), `disk.h/.cpp` (the `.dsk` layout and the
  bit-banger controller), `tape.h/.cpp` (MAME's VTech 1 waveform), `machine.h/.cpp` and `vtech.cpp`. Registered the
  core in `registry.cpp`, `src/cores/CMakeLists.txt`, `tests/CMakeLists.txt`. Next: build.
- 06:36 — First build: fixed the Z80 link's `m` (the Z80 stores a copy: initialise `cpu_link{this}`), the abstract
  `TapeHost::total_cycles`, and the optional snapshot name. The build then linked. `vitrine_tests "[vtech]"`:
  segfault on the first instruction; fixed the link initialisation and the first test passed (`READY`). Next: the
  picture.
- 06:39 — Dumped PNGs: all black. The PAL `pal_count_` went negative because `on_vdg_fs(true)` reset it while a
  pause was in progress; removed that reset (as the Dragon does). The picture then showed `VIDEO TECHNOLOGY /
  BASIC V1.2 / READY` in green on dark green with the VDG border. Laser 110 was monochrome; VZ-200 and Laser 310
  showed their inverse/V2.0 screens. Next: the keyboard.
- 06:44 — The `PRINT 6*7` test passed on the Laser 200 and Laser 310 (42). Added and passed the every-model boot
  test. Next: snapshots and disks.
- 06:47 — `.vz` snapshots: a BASIC game (`3D Pyramids`) reached its `PYRAMID HEIGHT` prompt and a machine-code game
  (`Cat, The`) drew its picture in the VDG's green graphics border. Next: disks.
- 06:52 — Disk: the DOS booted (`DOS BASIC V1.2`) with 64K but `DIR` did nothing. Found that the Z80 passes a
  16-bit I/O address (the high byte was the accumulator), so `out 0x10` was seen as `0x6110`; masked ports to
  eight bits in `Machine::in/out`. `DIR` then listed `T:SPDM 01`, `T:DISKMAG`, ... and `LOAD "DISKMAG"` + `RUN`
  drew the disk magazine's graphics. Next: cleanup, docs, allcores.
- 06:58 — Tried the `.cvz` files as tape: the ROM's loader decodes the leader, the 0xF0 marker and the name, then
  loses the data after printing the name. Analysed the `.cvz` payload: it is the VZ emulator's compressed snapshot
  (the header/name match a tape block by accident, the payload is a memory image whose first line link is not a
  valid address). Left in Open items. Removed the failing CLOAD test; added a waveform determinism test and the
  savestate determinism checks. Next: UI, notices and the full suite.
- 07:05 — Added `vtech` to `kKeySizes`, `.osk.vtech` to `ui/theme.rcss`, the TV bezel in `app.cpp`, the
  `docs/vtech.md` write-up, this log, the `docs/README.md` index row and the MAME notice/licence entry. Next:
  rebuild, run `[vtech]`, `[allcores]` and ctest.
- 07:20 — Rebuilt and ran the final checks: `vitrine_tests "[vtech]"` = 12 test cases, 223 assertions, all passing;
  `"[allcores]"` = 1316 assertions; `"[mc6847]"` = 21 and `"[dragon]"` = 1020 assertions; ctest `-R VTech` = 7/7.
  A 600-frame CLI run gave an 11.92 s WAV (50.32 Hz). The on-screen-keyboard test caught a missing `Key Minus` in
  the top row, now added. The full ctest suite was not run to the end: the shared machine was busy and the 10-minute
  shell limit cut it off; the VTech, allcores, MC6847 and Dragon suites were run instead.
