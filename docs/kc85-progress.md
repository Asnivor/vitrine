<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Robotron KC 85 work log

1. [ ] Read briefs, rules, MAME KC references and the local firmware and media.
2. [ ] Add the KC cassette format and the core skeleton; boot CAOS on every model.
3. [ ] BASIC and the keyboard; video modes and pictures.
4. [ ] Sound, cassette loading and recording.
5. [ ] Modules (RAM, ROM, M006 BASIC), D004 if time.
6. [ ] States, debug services, frontend, docs, full suite.

Initial checkpoint: read the brief, CLAUDE.md, code-style, MAME kc_driver.cpp, kc_m.cpp, kc_keyb.cpp,
kc_cas.cpp, kcbus_kc.cpp, ram.cpp, rom.cpp, d002.cpp, d004.cpp; surveyed firmware SHA-1s and TOSEC/MAME
media. No code changed or checks run. Next: the cassette format reader and the core skeleton.

## 2026-12-18

- Added `src/devices/storage/tape/formats/kc_cas` (KCC/KCB/TAP/TP2/KCM/SSS reader, one deck block
  per 128-byte record), its README and `[kc_cas]` tests; registered in `src/devices/CMakeLists.txt`.
- Added `src/cores/kc85/` (kc85.cpp, keyboard.*, modules.*, video.*, firmware.*), the CMake library,
  the registry entry and `tests/CMakeLists.txt` file. `vitrine_cli` builds (exit 0).
- All four models boot to the CAOS prompt: CLI dumps checked for `kc85_2` (HC-CAOS 2.2, default
  `caos22`), `kc85_3` (HC-CAOS 3.1), `kc85_4` (KC-CAOS 4.2), `kc85_5` (KC-CAOS 4.4). 300 frames each.
  CAOS 3.1 draws its menu around frame 220 and is only ready for keys by about frame 450.
- Keyboard protocol fixed from the CAOS ISR code: the U807 emits one impulse per tick, 7 ticks
  between impulses for a 1 bit, 5 for a 0, 14 for the end-of-code gap; the first bit is the shift
  state inverted (1 when SHIFT is up). CAOS's CTC3 keyboard timer (handler E189 in CAOS 2/3) times
  out after 20.9 ms and ignores the next impulse. With this, CAOS 2.2/3.1/4.2/4.4 accept typed lines.
- `[kc85boot]` and `[kc85basic]` pass: BASIC answers `PRINT 6*7` with 42 on 85/3, 85/4 and 85/5;
  on the 85/2 the M006 module (cart1=m006 plus the m006.bin image in the cartridge slot) is started
  with `JUMP 8`, which runs HC901-CAOS and its BASIC (checked to 42). Command: vitrine_tests.exe
  "[kc85]" (in progress).
- Next: determinism/state round-trip tests, video mode checks and pictures, sound, cassette load and
  record, D004, docs and the frontend touch points.

## Cassette format fix and real game load

- Found the real CAOS cassette bit timings from a recorded `CSAVE` of HC-BASIC: 1 bit = 3412
  T-states per full cycle, 0 bit = 1826, separator = 6428 (43/23/81 samples at 44.1 kHz, so about
  1025/1917/545 Hz). MAME's 1200/2400/600 Hz in kc_cas.cpp makes the fast half-cycle only 357 CPU
  cycles, short enough that the tape edge can arrive while CAOS's polling loop is clearing its edge
  counter; one lost edge shifts the bit framing and the block checksum fails. With the recorded
  timings CAOS loads KCC and TAP images (name and addresses printed, data in RAM).
- The keyboard's shift bit polarity and the U807 timing were corrected earlier; the CLI was stale in
  a probe, not the core (rebuilt `vitrine_cli`).
- Real software: `ali.tap` (unzipped from MAME's kc_cass list into `tests/data/local/kc85/roms/`)
  loads on the KC 85/3 via `SWITCH 8 3` + `LOAD`, `MENU` registers it, typing `ALI` shows the
  title screen "ALI (SUCHSPIEL) VEB Mikroelektronik Wilhelm Pieck Mühlhausen" in green/red/yellow
  (captured with `vitrine-cli run --script` and `client.screenshot`).
- Tape round trip (manual test): CSAVE "X" + Verify? N, export CSW, fresh kc85_3, BASIC, CLOAD "X",
  RUN printed 42.
- Next: make these Catch2 tests, determinism/state tests, video-mode tests, sound, docs and
  frontend touch points; D004 if time.

## Tests, docs and touch points

- Added tests `[kc85state]`, `[kc85keys]`, `[kc85video]`, `[kc85sound]`, `[kc85modules]`,
  `[kc85record]`, `[kc85load]` plus the existing boot/BASIC/M006 tests. `vitrine_tests.exe "[kc85]"`
  passes: 284 assertions in 11 test cases. `[allcores],[osk],[firmware]` pass (7591 assertions).
- Fixed test expectations: save/load audio comparison order; ALI's title uses dark green/dark red
  background pens (`switches` 0xA0 components) and CAOS auto-runs ALI after `LOAD` because its header
  has an execution address.
- Frontend: `kKeySizes` entry `kc85` (44dp), `.osk.kc85` theme, bezel `cm8833` in app.cpp.
- Licensing: `licenses/MAME-kc85-BSD-3-Clause.txt`, `licenses/MAME-kc85-GPL-2.0-or-later.txt`, two
  THIRD-PARTY-NOTICES rows; video headers given the MAME derivation notice.
- Docs: `docs/kc85.md`, index rows for kc85.md and kc85-progress.md, decision 43, open-items row.
- Next: check the CLI 600-frame WAV length, try a TOSEC file, run the full CTest suite, package if
  the release build is available; D004 remains an open item.

## Final checks

- `vitrine_cli run --core kc85 --frames 600 --sync model=kc85_4 --dump ...` printed 600 frames; WAV is
  2 channels at 48000 Hz, 575,059 frames = 11.98 s (12 s at 50 Hz). Dumped boot PNGs for the four
  models viewed at frame 300; ALI and TOSEC title screens viewed from screenshots.
- TOSEC `.kcc`: `3 Spiele (1988)(Holger Knablowski).kcc` loads on the KC 85/3 (`SWITCH 8 3`,
  `LOAD` prints `SPIELE1 02A0 3720`, MENU, `SPIELE1` shows the KNABI-SOFT menu with HASENJAGD, BURG,
  TROPFENFANGEN). Added `[kc85load]` section test; `[kc85]` passes 288 assertions in 12 cases.
- Shared device tests `[kc_cas]`, `[z80pio]`, `[z80ctc]` pass. Firmware resolves all ideal with
  `--firmware-dir tests/data/local/firmware`. `vitrine` frontend target builds.
- Started the full CTest suite in the background (`build/kc85-ctest.log`, PID in `build/kc85-ctest.pid`).
- Next: read CTest's result, tidy formatting, final report.

## Final checkpoint

- Full CTest suite: `ctest --test-dir build/win-msvc-debug -j 3` ran 1778 tests, 100% passed,
  5369.90 s. Log in `build/kc85-ctest.log`.
- Rebuilt `vitrine_tests` after tidying long lines and the firmware table; `[kc85]` passes 288
  assertions in 12 cases, `[allcores],[osk],[firmware],[kc_cas]` pass 7621 assertions in 6 cases.
- `vitrine-cli verify-determinism --core kc85 --frames 60` passes. `vitrine` (GUI) target builds.
- Local additions under `tests/data/local/kc85/roms/`: `m006.bin`, `m012.bin`, `m027.bin` (unzipped
  from MAME's kc_cart list) and `ali.tap` (unzipped from kc_cass) for the tests.
- Not done: D004 floppy emulation, D002's expansion slot, loader acceleration; see
  [kc85.md](kc85.md) Open items.
