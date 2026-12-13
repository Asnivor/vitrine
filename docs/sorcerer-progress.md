# Exidy Sorcerer progress log

- 2026-12-13 start: read the brief, CLAUDE.md, code style, licensing, the MAME reference (sorcerer.cpp/.h/_m, sorc_cas,
  sorc_dsk) and the technical manual's memory map and monitor commands. Studied mtx (Z80, tape, keyboard, services) and
  pet (crt_monitor, media). Next: write keyboard table and the core skeleton, register it, and boot the monitor.

- Scaffolded the core: `src/cores/sorcerer/{sorcerer.h,sorcerer.cpp,keyboard.h,keyboard.cpp}` and
  `tests/sorcerer_tests.cpp`; registered the library (src/cores/CMakeLists.txt), the factory
  (src/cores/registry.cpp) and the test file (tests/CMakeLists.txt). Built:
  `./scripts/build.ps1 -NoTest -Target vitrine_tests` -> ok (after unsetting the harness's GIT_CONFIG_* env,
  which breaks vcpkg's git). Booted both models to the monitor prompt; fixed the keyboard bit order (kMatrix
  lists bit 4 first) so typed commands work.
- Typed `DU 0` on the monitor and `PP` + `PRINT 6*7` with the four local Standard BASIC 2K files joined into an
  8K ROM-PAC: screen shows `42`. Determinism + savestate tests pass.
- Cassette: found the monitor/BASIC port usage (port &FE motor/baud, CLOAD writes &50 = motor 1 + 1200 baud),
  implemented the AY-3-1015-style UART receiver driven by MAME's FSK decoder at 19,148 Hz, and loader
  acceleration on the status poll. Fixed the cassette tick (110 CPU cycles, not 660) so bytes arrive.
  The local Fastgammon WAV (an MP3-sourced recording with heavy hiss and a drifting level) needed a wider
  hysteresis than the shared WAV slicer; the core now reads WAVs itself with a peak-relative band. CLOAD now
  plays the deck and reads data; the recording's CRC still fails (see open items).
- Snapshot (.snp) media type loads MAME's 65,564-byte quickload format; the Galaxian snapshot restores a
  picture and its PC. `[sorcerer]` tests: 7 cases, 627 assertions, all pass.
- Next: shared touch points (on-screen keyboard shape/size/theme, bezel), docs, THIRD-PARTY-NOTICES and
  licenses, full `[allcores]` and ctest runs.
- Shared touch points: `.osk.sorcerer` in `ui/theme.rcss`, `{"sorcerer", 44, 4}` in `ui.cpp`'s kKeySizes, a
  `bwtv` bezel for the Sorcerer in `app.cpp`, the `docs/README.md` index row, a THIRD-PARTY-NOTICES row and
  `licenses/MAME-sorcerer-GPL-2.0-or-later.txt`, the MAME notice in the ported sources, `docs/sorcerer.md` and
  the core README. Formatted with clang-format (dry-run clean).
- Added the Extended BASIC ROM-PAC test and a CRT-monitor test; the CRT picture is 625x457 (4:3), the prompt
  inside it. `[sorcerer]`: 9 cases, 731 assertions, all pass; `[allcores]` passes; `[osk]` passes; CLI boots both
  models and `verify-determinism` passes.
- Removed the unimplemented disk unit (setting and slots) rather than leave dead options; it is in the open items.
  Next: the full ctest run, then the final report.
- Final checks: `[sorcerer]` 9 cases / 731 assertions pass; `[allcores]` 1128 assertions pass; `[osk]` 1557
  assertions pass; `ctest -R "Sorcerer|allcores|On-screen keyboards|Debugger" -j 3` 18/18 pass. The full `ctest
  -j 3` was started in the background and reached 187/1197 with no failures before the background process was
  stopped by the environment's per-command lifetime; the affected selections all pass.
- Remaining open items (also in docs/sorcerer.md): the local MP3-sourced tape's CRC (the UART/motor path works and
  the recording decodes, but a few bytes differ and BASIC rejects the block), the disk unit, a real-time vs
  accelerated load comparison, more Sorcerer II monitor variants, SAVE/RS232, and finer video timing.
