# Galaksija core work log

- **2026-12-14 — study and reference.** Read `BRIEF-round3-common.md`, `CLAUDE.md`,
  `docs/code-style.md`, `docs/licensing.md`, the core contract (`src/emu/core.h`, `services.h`),
  the MZ/MTX/MSX cores and the shared Z80/AY/tape devices. Disassembled the Galaksija ROMs and
  MAME's `galaxy.cpp` / `gtp_cas.cpp` to work out the refresh-driven video, latch bits, the Plus
  ROM C `E3FB` IM 2 hi-res ISR, the `E0xx` token handlers and the GTP byte stream. Next: skeleton.
- **2026-12-14 — skeleton builds.** Added `src/cores/galaksija/` (core, keyboard, GTP tape), wired
  `src/cores/registry.cpp`, `src/cores/CMakeLists.txt`, `src/frontend/ui.cpp` `kKeySizes`,
  `ui/theme.rcss` `.osk.galaksija` and `src/frontend/app.cpp` bezel (`bwtv`). Command:
  `./scripts/build.ps1 -NoTest -Target vitrine_cli` → exit 0 (after clearing inherited `GIT_CONFIG_*`).
  Next: picture.
- **2026-12-14 — both models boot.** `vitrine-cli run --core galaksija --frames 120 --dump ...png`
  showed the Mipro logo, `READY` and `>` on Galaksija, and `*** GALAKSIJA PLUS ***` / `READY` on
  Plus. Added the initial Catch2 tests; `[galaksija]` passed 5 cases after fixing the test helper to
  read screen RAM through the `System Bus` domain. Next: keys, OLD, sound.
- **2026-12-14 — OLD and acceleration.** `OLD` through the ROM had the tape's initial level wrong
  (the deck's `level_` starts low; set it from the block's first level on Play Tape), and the
  accelerated byte reader at &0EDD initially did not reproduce its tail at &0E93 (`ADD A,B; LD B,A;
  RST 10` compare of HL/DE), so the loader stopped after one byte. Emulated that tail; Tetris
  (original) `.gtp` loaded to 0x2C3A = C3 and its TOSEC title screen rendered. Built the same-memory
  accelerated vs real-time test (Chariots of Fire). Next: Plus hi-res, media, tests.
- **2026-12-14 — Plus hi-res and AY.** Confirmed GRAPH switches to IM 2 (vector &E0FF → word
  &E3FB in ROM C) and the Plus ISR writes I/R/latch per 32-byte line. Removed MAME's 4-cell skip
  from the graphics branch (it dropped the first byte of each line); after centring the cell
  origin by 3 cells (8-cell borders) the hi-res GRAPH/PLOT and Svetleci Bicikli Plus title render
  correctly. `PRINT 6*7` → 42 on both models; `.gal`, WAV/CSW, snapshot, OSK and firmware tests
  added; `[galaksija]` passed 12 cases (838 assertions at the 11-case checkpoint, then the Plus game
  case added). Same-memory load test passes. `[allcores]` and `[osk]` pass. Next: docs and final run.
- **2026-12-14 — docs and final checks.** Added `docs/galaksija.md`, this log, the MAME BSD-3
  licence/notice rows and headers; rebuilt tests, CLI and frontend (`vitrine` target). 600-frame WAVs
  are 12.0 s each; final 200-frame dumps of both models were inspected. `[galaksija]` passed 12
  cases / 855 assertions; `[allcores]` (1598 assertions) and `[osk]` (2119 assertions) pass;
  `vitrine-cli verify-determinism --core galaksija --frames 200` PASS. A full `ctest -j 3` run was
  started but stopped after 10 minutes at test 221/1395 on the shared machine, with no failures seen;
  the targeted suites above are the core's final check. Next: report and review.
