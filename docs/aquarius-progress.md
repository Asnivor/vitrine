# Aquarius core: progress log

The worker's log for the Mattel Aquarius core (`aquarius`, branch `ds/aquarius`), one line per checkpoint so the
work can be picked up. The finished document is [aquarius.md](aquarius.md).

- 2026-12-14 06:10: read the brief, `docs/code-style.md`, `src/cores/msx/msx.cpp`, `src/cores/zx80/zx80.cpp`,
  `src/devices/video/tms9918/`, the tape deck and the MAME Aquarius reference (aquarius.cpp, aquarius_v.cpp,
  tea1002.cpp, mini.cpp, rom.cpp, ram.cpp, slot.cpp, aquarius_caq.cpp). Checked the local firmware's SHA-1s and
  the TOSEC media. Next: the TEA1002 component and the core skeleton.
- 2026-12-14 06:25: added `src/devices/video/tea1002/` (palette table, README, test) and `src/cores/aquarius/`
  (`aquarius.cpp/.h`, `keyboard.cpp/.h`, `caq.cpp/.h`); registered them in the registry, the two CMake lists
  and the tests; added the `.osk.aquarius` style, the OSK key size and the TV bezel. Command:
  `./scripts/build.ps1 -NoTest -Target vitrine_tests`; result: built after fixing the pad array type and the
  state-array spans. Next: boot every model and look at a PNG.
- 2026-12-14 06:44: the three models boot to "BASIC / Press RETURN key to start", typed `PRINT 6*7` answers
  `42` on all three, and a dumped PNG (`vitrine-cli run --frames 200 --dump`) shows the ROM's yellow start-up
  screen with black text. Persistence at 60 Hz: 600 frames = 10.057 s of WAV. Next: cartridges.
- 2026-12-14 06:55: an Astrosmash 16K `.bin` runs through the port-&FF scrambler (the ROM's own key from the
  cartridge header) to its title screen, teal with black logo text, and Night Stalker too; an 8K Zero-In shows
  the 16K window's mirror. Next: sound and the hand controllers.
- 2026-12-14 07:10: BASIC `SOUND(2000,20)` toggles port &FC 4000 times in 60 frames and the speaker's
  `StereoSynth` output peaks at 1946; Astrosmash started with P1 Button 1 writes the Mini Expander's AY
  (223,039 writes) and its output peaks at 9046. Hand-controller masks match MAME's MINI input masks. Next: tape.
- 2026-12-14 07:30: `.caq` and WAV load into the deck; `CLOAD` of `Window (2000)(-)(PD).caq` returns
  "Found: window / Ok". The accelerated loader (the ROM's reader loops at &1B62) takes 95 frames and a
  real-time load 1555; their RAM is identical. Fixed a bug where the wait loops were skipped even when the
  signal already matched (it raced through the tape). Next: docs, notices, all-core tests.
- 2026-12-14 07:40: tests: `vitrine_tests "[aquarius]"` = 13 cases, 937 assertions, all pass; `[tea1002]`
  passes. Next: `[allcores]`, the debugger test and the full suite.
- 2026-12-14 07:55: docs and licences: `docs/aquarius.md` (status, machines, hardware, firmware, controls,
  settings, media, tests, references, open items, decisions), `docs/aquarius-progress.md`, the docs index rows, a
  MAME Aquarius row in `THIRD-PARTY-NOTICES.md` and `licenses/MAME-aquarius-BSD-3-Clause.txt`; the derived files
  carry MAME's BSD notice and a `Derived from:` line. Next: the rest of the all-core/full checks.
- 2026-12-14 08:05: added a second tape integration test: the two-side Cute Cubes tape loads side 1 ("Found:
  CUBES / Ok"), its BASIC loader asks for side 2, and side 2's game screen appears ("ARRANGE THE CUBES...").
  Added a `.caq` modulation unit test. Tests now: 15 cases. `[allcores]` and `verify-determinism` pass.
  Next: rebuild, rerun the core tests, then the full ctest suite.
- 2026-12-14 09:15: rebuilt after the final test additions and ran the last checks: `[aquarius]` = 16 cases,
  996 assertions, all pass; `[tea1002]` passes; `[allcores]` = 1316 assertions, all pass; `verify-determinism`
  PASS. The full suite was run before the last comment/test-name changes: 1267 of 1267 tests passed in 3539 s.
  Next: none in this worktree; the changes are uncommitted for the main session.
- 2026-12-14 09:25: final CTest registration check: `ctest -R "Aquarius|TEA1002"` — 17 of 17 tests passed
  (31 s). The start screen's cycling paper colour was found while looking at the final PAL PNG (green /
  light blue-green / yellow), and the boot test now accepts any of the three. No open work in the worktree;
  the changes are uncommitted for the main session.
