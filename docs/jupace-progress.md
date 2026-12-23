# Jupiter Ace (`jupace`) progress log

Pick this up from the last line. Each checkpoint: what was done, the command run, its result, what is next.

- 2026-12-14 start: read the binding brief, `docs/code-style.md`, `CLAUDE.md`, the reference MAME driver
  (`tools/newcores/ref/jupace/mame/jupace.cpp`, `ace_tap.cpp`) and the manual. Studied `src/cores/zx81/zx81.cpp`
  (the closest template), `src/cores/msx/msx.cpp`, `src/cores/mtx` (loader acceleration), `src/cores/c16` and
  `src/cores/sorcerer` (CrtMonitor use). No commands run yet, no files changed.
- 2026-12-14: reversed the ROM's tape loader with a throw-away Z80 harness (MSVC, `src/devices/cpu/z80` is
  header-only) to design the accelerator: the loader is at &18A7; `&1911` waits for *two* level changes (one full
  tape period) by falling through from `RET NC` into `&1915` again; `&18FC` shifts 8 periods into a byte (MSB
  first) with the `LD L,1` sentinel making the 8th `RL L` exit; the bit is a period longer than B=&E2 counted in
  `&1915`'s poll loop. Command: `powershell -File C:\temp\run4.ps1` (a scratch harness outside the repo). Result:
  the ROM decodes MAME's `.tap` periods (0 = 476 us, 1 = 975 us) correctly. Next: write the core.
- 2026-12-14: wrote `keyboard.h/.cpp` (the 40-key matrix, legends, OSK rows, bindings), `jupace_tape.h/.cpp` (the
  `.tap` waveform, MAME's notice), `devices/storage/snapshot/ace` (the `.ace` decoder) and `jupace.cpp` (the machine,
  video a scanline at a time through `CrtMonitor`, the beeper, the loader acceleration, the media, the services,
  the factory). Wired `src/cores/CMakeLists.txt` and `registry.cpp`. Command:
  `powershell -File C:\temp\build2.ps1 vitrine_cores` (scratch script: VS dev shell, clears the inherited
  `GIT_CONFIG_*` variables that break vcpkg, then `scripts/build.ps1`). Result: built. `vitrine-cli run --core
  jupace --frames 100 --dump` showed the boot cursor. Fixed `video()` (it needed `rows_per_line` 2).
- 2026-12-14: keyboard works: `6 7 * .` typed through the controller prints `42  OK` (a Catch2 test, and a GUI
  `--click-keys` run with the on-screen keyboard). Command:
  `vitrine_tests.exe "[jupace]"`. Result: 1 case passing, then 6, then 14.
- 2026-12-14: tape: `LOAD divn` from a TOSEC `.tap` prints `Dict: divn`/`OK`; an accelerated and a real-time
  load leave the same dictionary, screen and variables; `0 0 BLOAD SCREEN` loads a tape's 768-byte screen (the
  bytes match the file); a TOSEC `.wav` loads too. The loader's design: the ROM at `&1911`/`&1915`/`&18FC`, the
  accelerator hooked at `&1915` (see the doc). `.ace` snapshots: Flutterer shows its saved screen and `go` starts
  the game; the 3K model refuses the image. Command: `vitrine_tests.exe "[jupace]"` → 293 assertions passing.
- 2026-12-14: `[allcores]` and `[osk]` pass; `verify-determinism` passes 600 frames; 600 frames of audio are
  11.98 s; the ROM's `FRAMES` counter reads 599 after 600 frames. Added `.osk.jupace`, `kKeySizes` and the
  `bwtv` bezel for the core, ran the GUI (`VITRINE_CONFIG`, `SDL_AUDIO_DRIVER=dummy`) and looked at the
  keyboard and a `--click-keys` typing run. Next: the full ctest suite, and the open items in `docs/jupace.md`.
- 2026-12-14 final checks: `[jupace]` 15 cases / 307 assertions passing; `[allcores]`,`[osk]`,`[debugger]` and
  the frontend/host/automation tags (137 cases, 8329 assertions) passing; `verify-determinism` passes; the
  firmware resolves (`vitrine-cli firmware --core jupace`: rom-a, rom-b, sp0256 all ideal). The full ctest suite
  was started twice but the machine carried three other workers' suites: it reached ~300 of 1267 tests with no
  jupace failure (three C64 disk tests failed under the load and pass when run alone). Stopped it to give the
  machine back. Next: whoever picks this up should run the full ctest on an idle machine; the open items in
  `docs/jupace.md` are the speech board against real software, the `.ace` register heuristics and the CLI's
  PNG dump not applying `rows_per_line`.
