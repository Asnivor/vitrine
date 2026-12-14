# VG5000 core progress log

Working log for the Philips VG5000 core (`vg5000`). One line per checkpoint: what was done, the command run and its
result, what is next.

- 2026-12-14: Read the common brief, `docs/code-style.md`, `docs/licensing.md`, MAME's `vg5k.cpp`, `ef9345.cpp/.h`
  and `vg5k_cas.cpp`, and the existing VTech/CGenie/MSX core structure. Firmware hashes confirmed with `sha1sum`
  (`vg5k_charset.rom` d0ef530b..., `vg5k_vg5k10.bin` 5ad1787a..., `vg5k_vg5k11.bin` 58eccce3...). Next: the shared
  EF9345 device in `src/devices/video/ef9345/`.
- 2026-12-14: Wrote the shared EF9345 device (`src/devices/video/ef9345/ef9345.*`, ported from MAME GPL-2.0+,
  with default BGR palette, 16K video RAM, busy/blink timers, 24x40/16x40/12x80, quadrichrome, accented and RAM
  character sets, border, state), its tests, the core skeleton (`src/cores/vg5000/`), CMake/registry/UI/theme touch
  points. Build succeeded after the palette state sync fix:
  `./scripts/build.ps1 -NoTest -Target vitrine_tests` → built; `vitrine_tests.exe "[ef9345]"` → 44 assertions in
  7 cases passed (later 54 in 8 with the user-defined-character test).
- 2026-12-14: Boot and picture. `vitrine-cli run --core vg5000 --frames 300 --firmware-dir tests/data/local/firmware
  --dump build/shot/f.png` produced the VG 5000 BASIC 1.1 screen (yellow background from MAT colour 6, black text,
  blue cursor, no corruption); cropping the monitor to the EF9345 active picture gave 492x270. Both BASIC models
  booted in `[vg5000]`.
- 2026-12-14: Keyboard. Read the ROM's keyboard layers at &11F9 and keyword table at &2D9E with the CLI
  disassembler and parsed them: 33 CTRL-layer keywords mapped to the AZERTY keys, CTRL+digits accents confirmed.
  Added CTRL keywords, accents and the second MAJ key (63 keys), rebuilt: typed `PRINT 6*7` test passed on both
  models (42 found in video RAM).
- 2026-12-14: Tape. Ported the `.k7` waveform to shared TapeBlocks; `CLOAD` loaded the TOSEC `Affichage des
  Polices EF9345` `.k7` through the ROM in real time; added loader acceleration (fixed-period edge skips with
  phase and poll-count compensation, plus the 3B8E sampler simulation); accelerated vs real-time RAM and VRAM at
  tape stop were identical (0 differing bytes). TOSEC `Space Invaders` loaded and showed its title screen; TOSEC
  `ROBIX` WAV loaded at 56K and showed its semigraphic title.
- 2026-12-14: Tests and checks. `vitrine_tests.exe "[vg5000]"` → 140 assertions in 9 cases passed;
  `"[ef9345]"` → 54 assertions in 8 cases; `"[allcores]"` → 1598 assertions; `"[osk]"` → 2129; `"[debugger]"` →
  1862. `vitrine-cli run --frames 600 --dump a.wav` → 576,000 frames at 48 kHz = 12.0 s on both models.
  Wrote `docs/vg5000.md`, READMEs, licence files and notices. Next: final build/ctest and report.
- 2026-12-14: Final style pass (printer stub comment, descriptive names in the EF9345 command handler), launcher
  strings (Philips VG5000, Radiola and Schneider in the description), README and licence files. Rebuilt and re-ran
  `"[ef9345]"` (54 assertions, 8 cases), `"[allcores]"` (1598), `"[osk]"` (2129), `"[debugger]"` (1862) and
  `"[vg5000]"` (140 assertions, 9 cases): all passed. `ctest -j 3` (1400 tests) did not finish within a 10-minute
  command limit; the targeted suites above all pass. `build/win-msvc-release`, `dist/` and `build/output/` were not
  rebuilt by this worker.
