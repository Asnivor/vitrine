# Dick Smith Super-80 (`super80`) progress log

Pick this up from the last line. Each checkpoint: what was done, the command run, its result, what is next.

- 2026-12-14 start: read the binding brief, `docs/code-style.md`, `CLAUDE.md`, the MAME reference
  (`tools/newcores/ref/super80/mame/super80*.cpp`), the shared Z80, Z80 PIO, CRTC 6845, tape deck and synth APIs, and
  the neighbour cores MSX/MTX/VTech/Jupiter Ace. Checked the local firmware hashes against MAME's ROM_START blocks
  (all 26 files match), the TOSEC `.ql` game files (a quickload memory image layout) and the MAME software lists
  (`super80_cass` is WAV, `super80_flop` is IMD). Next: write the core (keyboard, quickload, machine, factory) and
  register it.
- 2026-12-14 15:30: wrote `keyboard.h/.cpp` (the 8x8 PIO matrix and the printed 5-row on-screen keyboard), `quickload.h/.cpp`
  (the TOSEC `.ql` memory image format), `super80.h/.cpp` (all six models, the video DMA half-frame/halt model, the
  6845 engines, colour palette, speaker and 40 kHz cassette sampler, the monitor/BASIC tape signal, loader
  acceleration, MediaBay tape/quickload, debug services) and registered the core in `src/cores/CMakeLists.txt` and
  `src/cores/registry.cpp`; extended `Z80Pio` with `port_b_write` (its bit-control input match) and checked `[z80pio]`
  (23 assertions) and `[allcores]` (1598 assertions). Command: `powershell.exe -File build/b-super80.ps1 -Targets
  vitrine_tests` then the test executable. Result: `[super80]` 12 cases / 309 assertions pass, including all models
  booting, `PRINT 6*7` answered on all six, quickload Cross Chase on V1.2 and V, the WAV load in real time and
  accelerated to the same memory, monitor SAVE/LOAD at 300 and 1200 baud, BASIC SAVE/LOAD, and the speaker.
  Next: RAM DIP coupling, UI (theme/kKeySizes/bezel), docs, notices/licences, pictures and full ctest; disks if time.
- 2026-12-14 16:10: added the USB-free UI touch points (`.osk.super80` in `ui/theme.rcss`, key size 44/4 in
  `kKeySizes`, the `bwtv` bezel), `docs/super80.md` and the index/decisions entries, the core README, the MAME
  BSD-3-Clause licence and THIRD-PARTY-NOTICES row; centered the picture within the 384 x 240 / 770 x 312 raster;
  added tests for 16K/32K/48K RAM, the MAME ROM versions, DIP switches, Play/Stop and the speaker; formatted the
  core with clang-format. Build commands: `build/b-super80.ps1 -Targets "vitrine_tests vitrine_cli vitrine"` (all
  link). Results: `[super80]` 15 cases / 371 assertions pass, `[osk]` 2131 assertions pass, `[allcores]` 1598
  assertions pass, `[z80pio]` 23 assertions pass, `[firmware]` 967 pass, `vitrine-cli verify-determinism --core
  super80` passes, CLI dumps show the centred green title/prompt on the original and 6845 machines and Cross
  Chase's title screen from the TOSEC `.ql`; 600-frame WAVs are 12.0 s (original) and 12.012 s (V). Remaining open
  item: disks (WD2793/Z80DMA and `.imd`); next: full ctest.
- 2026-12-14 16:40 final checks: `[super80]` 15 cases / 371 assertions pass; the 15 registered ctest cases pass
  (`ctest -R "Super-80"` 15/15 in 20.1 s); `[osk]` 2131, `[allcores]` 1598, `[z80pio]` 23, `[firmware]` 967 pass;
  `verify-determinism` PASS; frontend (`vitrine`) and `vitrine-cli` relink. Inspected CLI PNG dumps of every model
  and Cross Chase; WAV lengths 12.0 s / 12.012 s. The full ctest was attempted twice but hit the 10-minute shell
  limit on the loaded shared machine (no Super-80 failure appeared; other workers' tests were running). Open item
  left: the R/V WD2793/Z80DMA disk interface and `.imd` super80_flop images.
