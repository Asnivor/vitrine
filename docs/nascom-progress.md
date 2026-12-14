<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Nascom core progress log

Worker: core `nascom` (Nascom 1 and Nascom 2), branch `ds/nascom`.

- **2026-12-14 (start)** Read `BRIEF-round3-common.md`, `CLAUDE.md`, `docs/code-style.md`,
  `docs/licensing.md`, the MAME reference `tools/newcores/ref/nascom/mame/nascom1.cpp` and
  `nascom_dsk.cpp/.h`, and the neighbouring cores (`mz`, `sorcerer`, `jupace`, `zx81`, `msx`).
  Surveyed the local firmware (`tests/data/local/firmware/nascom/`, SHA-1s computed) and the TOSEC
  and MAME media sets. Found that TOSEC `.cas` is a logical tape-block image (records of
  0x00 0xFF 0xFF 0xFF 0xFF plus a 5-byte header, up to 256 data bytes and a checksum) and `.nas`
  is the textual memory-dump format MAME's snapshot loader uses.
- **2026-12-14 (skeleton + boot)** Wrote `nascom.h/.cpp`, `keyboard.h/.cpp`, `uart.h/.cpp`,
  `cassette.h/.cpp`; registered `nascom` in `registry.cpp`, `src/cores/CMakeLists.txt` and
  `tests/CMakeLists.txt`. Built `vitrine_tests` and `vitrine_cli`; booted Nascom 2 to
  `-- NAS-SYS 3 --` and Nascom 1 to `NASBUG 4`/`>`. Typed `J` + Enter + Enter then `PRINT 6*7`
  (Shift+Colon for `*`); screen showed `42`. Nascom 1 `A 15 15` shows `002A`. Checked every
  monitor ROM's boot screen; Nas-Sys 3 (NET) needs the network card (open item).
- **2026-12-14 (video/timing)** Changed the raster to 648 dots/line at 10.125 MHz, 312 lines,
  50.08 Hz, so the 48-column text sits inside a visible border at 4:3; fixed an `int` overflow in
  cycles-per-line for 4 MHz. Tested the border/aspect and the 11.98 s WAV from a 600-frame CLI dump.
- **2026-12-14 (media)** Implemented `.cas` record parsing and waveform encoding; monitor `R`
  loads TOSEC Breakout and `E1000` shows `BLUE LABEL SOFTWARE`, on Nascom 2 and Nascom 1.
  Implemented `.nas` snapshot loading (trailing `.` line ignored). Fixed the deck's initial level
  and a tape-clock/motor-stop bug in acceleration (`TapeHost::total_cycles` now clamps to the tape
  clock during acceleration) so BASIC `CLOAD` and monitor `W` round-trip through CSW, and
  accelerated vs real-time loads match.
- **2026-12-14 (tests + docs)** Wrote 13 Catch2 tests (all pass: 2455 assertions after the final checks); `[allcores]`
  and `[osk]` pass. Added `.osk.nascom`, the `nascom` key size, the `bwtv` bezel choice,
  `README.md`, `docs/nascom.md`, this log, the third-party notice and the GPL-2.0-or-later
  licence file. Next: final `ctest` run and report; open items are disks, Nas-Sys 3 NET and
  `.tap`/`.chr`.
- **2026-12-14 (final checks)** Added the `.nas` game title-screen check (3D Maze runs from its snapshot
  with `E1000`), the binding checks, the theme/bezel/key-size shared edits and the open-items rows.
  `[nascom]` passed (13 cases), `[allcores]` and `[osk]` passed. The full `ctest -j 3` suite was started
  in the background after those checks and passed: 100% tests passed out of 1496 (2531.08 s).
- **2026-12-14 (final)** Added a short closing gap after each encoded `.cas` block so the
  UART's stop-bit clock runs past the last byte at 1200 baud (the final checksum byte was
  otherwise missed); removed the temporary debug prints. Rebuilt `vitrine_tests`; `[nascom]`
  passes all 13 cases (2455 assertions) and `[osk]` passes (2407 assertions in 1 case). Rebuilt
  `vitrine_cli`. Open items are unchanged (disks, Nas-Sys 3 NET, `.tap`/`.chr`).
