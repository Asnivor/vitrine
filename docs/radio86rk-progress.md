# Radio-86RK core progress log

Started 2026-12-14.

## 2026-12-14 — shared devices

- Listed firmware and media: `tests/data/local/firmware/radio86rk/` (MAME sets: radio86, radio16, radio4k,
  radiorom, radioram, rk7007, rk700716, mikron2, kr03, impuls03, apollo/apogee, mikrosha, m86rk, partner,
  spektr01); media in `tests/data/local/radio86rk/{cpu_tests,mame-sl,tosec-2025}`.
- `src/devices/cpu/i8080/`: superzazu's 8080 ported as `I8080<Link>`, with disassembler, README, tests
  (`src/devices/cpu/i8080/tests/i8080_tests.cpp`), licence `licenses/superzazu-8080-MIT.txt` and
  THIRD-PARTY-NOTICES row. Command: `./build/win-msvc-debug/tests/vitrine_tests.exe "[i8080]"` → all 8 test cases
  pass (the four exercisers TST8080/CPUTEST/8080PRE/8080EXM, including 4924 cycles for TST8080 and 23,803,381,171
  for 8080EXM). 8080EXM is tagged `[.slow]`; it ran well inside the 300 s cap, re-time later.
- `src/devices/video/i8275/`: Intel 8275 CRTC (MAME port) with host interface, README, tests. Command:
  `vitrine_tests.exe "[i8275]"` → 3 test cases / 59 assertions pass.
- `src/devices/io/i8257/`: Intel 8257 DMA controller (MAME port) with reverse read/write mode, README, tests.
  Command: `vitrine_tests.exe "[i8257]"` → 4 test cases / 38 assertions pass.
- `src/devices/storage/tape/formats/rk_cas/`: RK/RKR/GAM tape format (MAME rk_cas), README, tests. Command:
  `vitrine_tests.exe "[rk_cas]"` → 3 test cases / 31 assertions pass.
- Licences: `licenses/MAME-radio86-BSD-3-Clause.txt` and THIRD-PARTY-NOTICES rows added.
- Next: the `radio86rk` core itself: I8080 at 16 MHz/9, 8255 keyboard, 8275+8257 video/DMA, 8253 sound on
  Mikrosha/Apogey, cassette, OSK, debug services, tests and docs.

## 2026-12-14 — core, video, tape, tests

- Core `src/cores/radio86rk/`: Radio-86RK (32K, default), Radio-86RK 16K, Mikrosha and Apogey BK-01.
  The 8080 at 16 MHz/9, 8255 PPI (keyboard and cassette; optional port B output callback added to
  `devices/io/ppi8255`), 8275 at 16 MHz/12 fed by 8257 channel 2 (the CPU held through HOLD/HLDA),
  character generator, Apogey 8253 speaker through `StereoSynth` at 16 MHz.
- CLI checks: `vitrine-cli run --core radio86rk --frames 600 --dump ...` produced 575,856 samples at
  48 kHz = 11.997 s (exact 600 / 50.0125 Hz) for Radio-86RK and Apogey; PNGs of all four models
  inspected: monitor prompts (РАДИО-86РК `-->`, МИКРОША `->`, АПОГЕЙ BK-01 `=>`), Apogey title
  highlight, text inside the 78x30 border on a 468x300 4:3 picture.
- Keyboard: matrices from MAME's Radio-86RK/Apogey and Mikrosha ports, Latin names with Cyrillic
  JCUKEN legends in `keyboard.cpp`; six-row `.osk.radio86rk` style added to `ui/theme.rcss`,
  `kKeySizes` in `src/frontend/ui.cpp`, TV bezel in `src/frontend/app.cpp`.
- Tape: RK/RKR/RKA/RKM/RK8/GAM/WAV/CSW via MediaBay; monitor I loads TOSEC constmag and each
  model's BASIC; monitor O records and loads back (CSW round-trip test); acceleration folds the
  monitor's wait and delay loops and moves the tape by the same cycles, with a same-memory test
  against real time.
- Tests: `vitrine_tests.exe "[radio86rk]"` → all tests pass (boot 4 models, monitor D command,
  BASIC PRINT 6*7 = 42 on all four models, state determinism, media formats, accelerated vs
  real-time memory, O/I recording round-trip, audio length + Apogey 8253 speaker, debug
  services/hooks). Engine tests: [i8080] 8 cases, [i8275] 3, [i8257] 4, [rk_cas] 3, all pass.
- Docs: `docs/radio86rk.md` (status, machines, hardware, references/licences, firmware SHA-1s,
  controls, settings, media, tests/results, open items, decisions), index row in `docs/README.md`,
  notice rows and `licenses/MAME-radio86-BSD-3-Clause.txt`, `licenses/superzazu-8080-MIT.txt`.
- Open items: Partner-01.01 and other MAME variants not built; 8276/double-spaced rows not in the
  shared 8275; Mikrosha cartridge slot not exposed; CPU holds between instructions.
