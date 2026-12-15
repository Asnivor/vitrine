# CBM-II core progress log

Worker worktree: `G:\Repos\vitrine-wt\cbm2` (branch `ds/cbm2`).

## 2026-12-14

- Read the common brief, `CLAUDE.md`, `docs/code-style.md`, `docs/licensing.md`, MAME's `cbm2.cpp`,
  `m6509.*`, `6525tpi.*`, the PET core (IeeeDrive, media), the shared 6502/CRTC/VIC-II/SID/CIA/ACIA devices
  and the core tests/media/firmware layout.
- Analysed the B128/B256/CBM610/620 and high-profile ROMs: CRTC init tables at `$EC6F` (HP 109x367 chars,
  LP NTSC 127x262, LP PAL 128x313), KERNAL uses the 6509's bank-Y register through `(zp),Y`, TPI1/TPI2
  wiring, IEEE-488 handshake through TPI1/CIA, TOD timer at 2x mains.
- Next: add the 6509 variant to `devices/cpu/m6502`, the `devices/io/mos6525` TPI device and their tests.

- Added `M6502Variant::Nmos6509` (bank registers, bank-Y `(zp),Y`, 20-bit Link) and `[m6509]` tests;
  built `vitrine_tests` (`./scripts/build.ps1 -NoTest -Target vitrine_tests`) and `[m6509]` passed.
- Added `devices/io/mos6525` (6525 TPI) with `[tpi6525]` tests, README and MAME notice/licence; passed.
- Built the core (`src/cores/cbm2`: machine, media/disk, keyboard, osk, core wrapper) and registered it;
  all nine models boot to BASIC 4.0 and answer `PRINT 6*7` with ` 42` in `[cbm2]`.
- Video dumped with `vitrine-cli`: B128 768x240 green text with border, CBM 610 cursor, B128-80HP
  14-line text, P500 420x235 cyan border/white screen/blue text; WAV length matches frame rate
  (250 frames: 4.16 s NTSC, 5.01 s PAL).
- IEEE-488 device 8 adapted from the PET core; fixed directory-line padding (NUL caused phantom line
  18258) and made channel reads continue across repeated TALK (BASIC 4.0 `DIRECTORY`). `DIRECTORY` lists
  cbm2_flop and p500_flop; `LOAD"VIEW BAM",8` + `RUN` displays its menu. State round-trip and determinism
  tests pass. Host bindings typed `PRINT 6*7`.
- Added UI touch points: `kKeySizes` cbm2, `.osk.cbm2` style, CBM/C1702 bezel choice; docs/cbm2.md,
  core README, notices/licence, docs index row.
- Next: run `[allcores]`/full ctest, check debugger test, clean up and report.

- Verified `[debugger][allcores]` (debugger steps every core, leaving CBM-II exactly as an undisturbed
  run) and `[osk]` (on-screen keyboard controls are all controller buttons).
- Regenerated `docs/firmware.md` from `vitrine-cli firmware --markdown` (adds the `cbm2` section only).
- Added P500 `p500_flop` DIRECTORY test and disk-mounted state round-trip test.

- Final checks: rebuilt `vitrine_tests` and `vitrine_cli`; `[m6502],[m6509],[tpi6525],[osk]` and the
  full `[cbm2]` set pass; 600-frame WAVs measured 9.99 s (B128), 12.02 s (CBM 610), 10.02 s (P500) and
  11.97 s (P500P). A full `ctest -j3` run exceeded the 10-minute command limit here; the core's, shared
  device's, OSK and `[debugger][allcores]` tests were run directly and pass.
