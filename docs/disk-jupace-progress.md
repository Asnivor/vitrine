# Jupiter Ace Deep Thought disk interface progress log

Pick this up from the last line. Each checkpoint: what was done, the command run, its result, what is next.

- 2026-12-14 start: read the binding briefs (`BRIEF-disk-common.md`, `BRIEF-round3-common.md`),
  `docs/code-style.md`, `CLAUDE.md`, `docs/jupace.md`, `docs/open-items.md`. Read the Deep Thought hardware page,
  the DOS disassembly and the ROM: ports are ACIA at 01/03/21/23 and PIA at 09/0B/0D/0F/29; the 6821 PIA's PA0-2
  are the drive's index, track 0 and write protect inputs, PA3/4/5/6 are write enable, direction, step and motor
  on; PB0 is side select and PB1-4 are drive selects, all active low. Read the schematic: the Z80 I/O cycle
  strobes E, A5 is the chips' R/W line (hence read ports +&20), ACIA selects on A0=1, A3=0, A4=0, A6=0; PIA selects
  on A0=1, A3=1, A4=0, A6=0 with A1/A2 its RS selects. Read `deepthought/dti.txt` for the .dti format facts.
  Studied `devices/io/mc6821`, `devices/io/mc6850` and a floppy core's media/state services. Next: write the .dti
  reader/writer and the interface device.
- 2026-12-14: wrote `src/cores/jupace/dti.cpp/.h` (the .dti reader/writer and Deep Thought DOS catalogue reader),
  `src/cores/jupace/deep_thought.cpp/.h` (the MC6821/MC6850 interface, 25,000-slot track model, PIA lines,
  transmitter, savestate) and wired the sync setting `deepthought`, the two boot-ROM patches, the DOS ROM at
  &F000-&FFFF (`jupace.dos`, SHA-1 53ddcced...), the "disk" MediaBay slot (.dti), DriveActivity, DriveLight and
  DiskInfo into `jupace.cpp`; added the .dti branch to `vitrine-cli disk-info`. Command:
  `powershell -File C:/temp/build_jup.ps1 -Target vitrine_tests`. Result: built. Added
  `src/cores/jupace/tests/jupace_disk_tests.cpp`: 6 cases, 353 assertions passing (XFORMAT, CAT, DSAVE, reset,
  DLOAD and run; write-back; DiskInfo; DriveActivity/DriveLight; write protect; savestate and determinism;
  format round-trip); `[jupace]` 21 cases, 652 assertions passing. Next: CLI disk-info and a dumped picture.
- 2026-12-14: verified the DOS end to end in Catch2: XFORMAT on a blank 40-track `.dti` catalogues 40 tracks
  of 2048 bytes (`FREE` 77824); `: hi 42 . ;`, `dsave hi`, `cat` shows `hi 0013 dict` and `012800 bytes free`;
  reset, `dload hi`, `hi` prints `42 OK`; `MediaBay::written` returns the `.dti` and
  `write_dti(read_dti(written)) == written`; a fresh session reads the written image; DiskInfo lists the
  catalogue; DriveActivity/DriveLight report the 5.25" drive and its motor; a write-protected format is refused
  and leaves the image unchanged; savestates carry the written tracks and replay deterministically. Commands:
  `powershell -File C:/temp/build_jup.ps1 -Target vitrine_tests`; `vitrine_tests.exe "Deep Thought*"` ->
  6 cases, 353 assertions passing; `vitrine_tests.exe "[jupace]"` -> 21 cases (2 TOSEC skipped), 652 assertions
  passing; `"[allcores]"` 1551 assertions and `"[osk]"` 2066 assertions passing.
- 2026-12-14: CLI checks: built `vitrine_cli`; `vitrine-cli firmware --core jupace --firmware-dir ...` lists
  `jupace.dos: ideal` (SHA-1 53ddcced...); `list-cores` shows `--sync deepthought=true|false (default false)`;
  `verify-determinism --sync deepthought=true --frames 200` passes. A Lua script drove the controller to
  XFORMAT/DSAVE/CAT/Reset/DLOAD/hi on a blank `.dti`; the CAT screenshot shows `hi 0013 dict / 012800 bytes
  free / OK`, and `vitrine-cli run --script ... --dump C:/temp/dt_dump/f.png` from the saved state shows
  `hi 42 OK`. `vitrine-cli disk-info` on a formatted `.dti` prints the geometry, `Deep Thought DOS`,
  `free 75776 bytes` and `hi 19 DICT`. Next: full ctest and docs check.
- 2026-12-14: final checks: `vitrine_tests.exe "[jupace]"` 21 cases (2 skipped), 652 assertions; `[mc6821]`
  4 cases, 30 assertions; `[allcores]` 1551 assertions; `[osk]` 2066 assertions; `ctest -R "Deep Thought|Jupiter
  Ace|MC6821"` 24/24 passed (one skipped). The full `ctest -j 3` ran 154 of 1342 tests with no failures before
  the 10-minute command timeout; stopped the three leftover `vitrine_tests` PIDs it had started (no failure
  seen in the portion run; rerun on the main session's idle machine if wanted). Firmware manager resolves
  `jupace.dos` as ideal; `verify-determinism --sync deepthought=true` passes 200 frames; the CLI `disk-info`
  and dumped PNG were checked. Docs updated (`docs/jupace.md`, `docs/open-items.md`, `docs/README.md`). Done.
