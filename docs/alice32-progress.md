<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Alice 32 / Alice 90 work log

- 2026-12-14: started. Read the brief, `docs/code-style.md`, `docs/mc10.md`, `docs/mc10-progress.md`, the mc10 and
  vg5000 cores, the EF9345 device and MAME's `mc10.cpp` (`alice32_state`, `alice90`). Firmware SHA-1s:
  `alice32_alice32.rom` = `f34e61c3cf711fb59ff4f1d4c0d2863dab0ab5d1` (16K, MAME `alice32.rom`, also MAME's
  `rom_alice90`), `alice32_charset.rom` = `d0ef530be33bfc296314e7152302d95fdf9520fc` (8K EF9345 charset, MAME
  `charset.rom`). Found the Alice 32 ROM's cassette bit reader at &FF1E (same code as the MC-10/Alice &FF22 with the
  variables at &327D/&327E/&322C, wait loop at &FF28), so the loader acceleration can be parameterised per model.
  Next: add the two models to the machine (memory map, EF9345, keyboard, tape) and boot them.
- 2026-12-14: added the two models to `mc10`: `Model::Alice32`/`Alice90`, `rom_size`/`rom_base`/`ram_base`
  helpers, the 16K ROM at &C000, RAM at &3000 (Alice 32 8K/24K, Alice 90 32K), the EF9345 on &BF20-&BF29 with its
  8K character ROM and 50.32 Hz 312-line PAL field (27 scanline updates, 336/492 x 270 picture, 4:3 virtual size),
  DAC-only &BFFF for Alice 32/90, the Alice 90 single-column &BFFF read, the same AZERTY keyboard matrix/shape,
  firmware declarations `mc10.alice32`/`mc10.alice32.charset` (SHA-1s checked with `sha1sum`). Built and ran:
  `vitrine_tests.exe "[alice32]"` passes boot of both models and `PRINT 6*7` -> `42`.
- 2026-12-14: found the Alice 32 ROM's cassette bit reader is at the same &FF22/&FF2C as the MC-10/Alice (its
  variables at &327D/&327E/&322C); fixed the acceleration dispatch to &FF22 and ran the accelerated vs real-time
  same-memory tests (Mode-CLS `.cas` on Alice 32, IVA Tape 2 `.k7` on Alice 90). Added TOSEC load tests: Mur de
  Briques `.k7` and Mode-CLS `.cas` on Alice 32, Galixian `.k7` on Alice 90; inspected the dumped screenshots
  (`build/scratch/mur_run.png`, `galixian_run.png`): coloured bricks and the yellow/magenta Sprites title.
  `vitrine_tests.exe "[alice32]"`: 3035 assertions in 11 cases passed; `vitrine_tests.exe "[mc10]"`: 3446
  assertions in 25 cases passed.
- 2026-12-14: dumps: 600-frame `vitrine-cli run` for Alice 32 and Alice 90 gives 11.924 s of 48 kHz stereo WAV
  (50.32 Hz); PNGs show the black-on-green 32x16 BASIC text window inside the black border. Updated
  `docs/mc10.md`, `docs/README.md`, the THIRD-PARTY-NOTICES row and the derived-from comments. Next: run
  `[allcores]`, `[ef9345]`, `[m6801]`, `[vg5000]`, firmware CLI check and the full test suite.
- 2026-12-14: verification: `[mc10]` 3446 assertions in 25 cases passed; `[allcores]` 1786 assertions passed;
  `[ef9345]` 54 / 8 passed; `[m6801]` 370 / 5 passed; `[vg5000]` 140 / 9 passed; `vitrine-cli firmware --core mc10
  --firmware-dir tests/data/local/firmware` resolves all four ROMs as ideal; CTest `-R "MC-10"` 25/25 passed. Full
  `ctest -j 3` was stopped by its 550 s timeout while running slow unrelated C64 cases (none touching this work).
  Docs updated (`docs/mc10.md`, `docs/README.md`, `THIRD-PARTY-NOTICES.md`, this log). Left as uncommitted changes.
