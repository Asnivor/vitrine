# P2000T core progress log

Working log for the Philips P2000T/P2000M core (`p2000t`). One line per checkpoint: what was done, the
command run and its result, what is next.

- 2026-12-14: Read the common brief, `CLAUDE.md`, `docs/code-style.md`, `docs/licensing.md`, MAME's
  `p2000t.cpp`, `mdcr.cpp/.h`, `p2000t_cas.cpp/.h` and `saa5050.cpp`, and the existing Z80 cores. Confirmed
  the local firmware hashes with `sha1sum`: `p2000t_p2000.rom` `4dbb28ad...` (4096), `p2000t_basic.rom`
  `fb510043...` (16384), `p2000t_p2000m_p2000.chr` `4e1c59dc...` (2240). Next: the shared touch points and
  core skeleton.
- 2026-12-14: Created `src/cores/p2000t/` (`p2000t.cpp/.h`, `machine.cpp/.h`, `mdcr.cpp/.h`,
  `keyboard.cpp/.h`, `tests/p2000t_tests.cpp`), registered the core in `registry.cpp` and CMake, added the
  `.osk.p2000t` style, `kKeySizes` entry and P2000M bezel selection. Build after the fixes to the phase
  decoder getters and inline `CpuLink` methods:
  `./scripts/build.ps1 -NoTest -Target vitrine_tests` -> built, core registered as Philips.
- 2026-12-14: Boot and picture. Both models booted to the BASIC prompt (`Ok`), teletext showed its colours
  and the P2000M monochrome 80-column display showed the text; fixed P2000T double-height row handling
  (reuse the row and skip the next) and P2000M mirrored glyphs (character ROM bit 5 is leftmost). Looked at
  the boot PNGs: P2000T 768 x 576 cyan/yellow teletext in a black border; P2000M 768 x 312 white on black.
- 2026-12-14: Keyboard. Built the 74-key matrix from MAME's rows/bits and legends, the five physical
  on-screen rows (wide Space/Return/Shift, keypad at right), default bindings and the OSK style; typed
  `PRINT 6*7` -> `42` on both models through the controller buttons (shift held a frame before the key,
  as the ROM scans shift last).
- 2026-12-14: Video/CTC and RAM. Added port &94 RAM banking, P2000M attribute RAM (reverse, underline,
  blink, remap, cursor), SAA5050 teletext including double-height, scroll and width-80 latch, and the
  shared CTC on &88-&8B with channel 3 triggered by VSYNC and IM2/RETI. All six RAM options boot; bank
  switching checked with an injected Z80 program.
- 2026-12-14: MDCR cassette. Ported the phase decoder and `.cas` waveform to integer 1/35 MHz time units;
  fixed forward/reverse so a port &10 write does not reset the decoder every time (MAME semantics: forward
  only on fwd=1, reverse clears forward); direct test reproduces the mark/sync/header bits and forward /
  rewind positions. TOSEC `Space Attack` auto-loads and shows its cyan `SPACE ATTACK` title with the
  yellow/white menu; `Snakeygame` CLOAD tested. Added bounded loader acceleration at ROM addresses &096A
  and &09B4 after the unbounded jump crossed timeout gaps; accelerated and real-time program bytes and
  video RAM are identical and accelerated is faster.
- 2026-12-14: Recording. `CSAVE` to a blank CSW tape records, writes back CSW, parses, reloads through
  `CLOAD` and runs to print `42`. Fixed `/Cassette fout E` by keeping leading silence and an erased tail
  to the old tape length so the ROM's post-save checks see a valid tape; the test waits for the deck to
  stay stopped because CLOAD stops and restarts the motor between passes.
- 2026-12-14: Tests and audio check. `vitrine_tests.exe "[p2000t]"` -> 14 cases, 645 assertions passed;
  `"[osk]"` -> 2739; `"[allcores]"` -> 2068; `"[debugger]"` -> 2332. The 600-frame CLI dump's WAV was
  575,999 stereo frames instead of 576,000 because the shared synth truncated the first frame's
  `50000 * 48000 / 2500000` (959.999...); added a one-T-state pre-advance of the sample position at
  power-on/reset and a total-samples check in the test. Next: regenerated docs, notices/licence, final
  build, tests and ctest.
- 2026-12-14: Final pass. Rebuilt `vitrine_tests` and `vitrine_cli`; the 600-frame WAV now has 576,000
  stereo frames (12.0 s); `vitrine_tests.exe "[p2000t]"` -> 14 cases, 645 assertions passed; `"[allcores]"`
  -> 2068; `"[osk]"` -> 2739; `"[debugger]"` -> 2332. After the small test formatting and README edits the
  tests were rebuilt and `[p2000t]` re-run (645 assertions) passed. Full `ctest --test-dir build/win-msvc-debug
  -j 3` -> 1599/1599 tests passed (100%, 3781.54 s). Wrote `docs/p2000t.md`, this log, the core README, the
  MAME P2000 licence and notices row, docs index/decisions/open-items and the generated firmware section.
