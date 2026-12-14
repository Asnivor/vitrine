# Sega SC-3000 core: progress log

A line at every checkpoint: what was done, the command and its result, what is next.

- 2026-12-14 start: read `BRIEF-round3-common.md`, `CLAUDE.md`, `docs/code-style.md`, `docs/licensing.md`, the MSX,
  MTX, SVI and MZ cores, the shared TMS9918, SN76489, PPI8255 and tape devices, and the MAME references
  (`sg1000.cpp`, `sk1100.cpp`, `sk1100prn.cpp`, `sc3000_bit.cpp`, `sf7000.*`). Measured the local firmware SHA-1s
  (`sc3000_sf7000_ipl.rom` = 77339a6d..., `sg1000_omv1000_omvbios.bin` = 6d7c64dd...). Studied the BASIC Level II
  and III cartridges: Level III maps 32K ROM at &0000-&7FFF and 32K RAM at &8000-&FFFF (its startup tests
  &C800 and scans &8000-&FFFF). Next: write the core skeleton (`sc3000.cpp`, `keyboard.*`, `cartridge.*`,
  `tape.*`), register it, add the UI touch points, build.
- 2026-12-14 core skeleton builds and BASIC Level III boots: wrote `src/cores/sc3000/{sc3000,keyboard,cartridge,tape}.*`,
  registered the core in `registry.cpp`, `src/cores/CMakeLists.txt` and `tests/CMakeLists.txt`, built `vitrine_tests`
  and `vitrine_cli` (exit 0). Closed `basic3.bin` (auto-detected BasicL3, 32K RAM at &8000-&FFFF) boots to
  "26620 Bytes free / Ready" with the green screen; typed `PRINT 6*7` shows 42 on SC-3000 NTSC and PAL. Girl's Garden
  on the SG-1000 shows its title screen (PNG checked). Othello (RAM at &8000) shows its title; Terebi Oekaki needed
  the tablet interface at &6000/&8000/&A000 (now boots to its drawing screen). WAV tapes load through BASIC with
  acceleration (Mad Mummy Pt1: real 938 frames, accelerated 363 frames) to the same program memory; BASIC SAVE
  records a CSW that loads back, and a `.bit` conversion of it loads too. Next: tests for models, joysticks,
  mappers, audio/determinism, UI touch points, docs and licences.
- 2026-12-14 tests and touch points: added `[sc3000]` tests for the four models' frame rates, BASIC Level III
  typing NTSC/PAL, BASIC Level II, determinism and savestate replay, the border/aspect, SN76489 sound and its
  log, both joysticks on every model, the cartridge boards, Othello and Terebi Oekaki, the SG-1000 games, the
  keyboard rows/controls, the WAV tape real-time/accelerated comparison and the SAVE CSW/.bit round trip; all 13
  tests pass. Added `.osk.sc3000`, the key size (`sc3000`), the TV bezel and the MAME BSD-3 licence/notice row.
  600-frame CLI dumps: 9.996 s NTSC and 11.942 s PAL audio; BASIC's green screen, SG-1000 Girl's Garden, Othello
  and Terebi Oekaki PNGs checked. `[allcores]` passes (empty cartridge slot reads RET so the Z80 idles; power-on
  RAM is all zero). Next: docs, then SF-7000 if time.
- 2026-12-14 SF-7000: added `sf7000.*` and the `sf7000` sync setting (64K RAM, IPL from optional firmware
  `sc3000.sf7000`, 8255, uPD765A, 3" drive, raw `.sf7` images, DiskInfo/DriveActivity/write-back). Disk BASIC
  1.1p from the local `basic.zip` boots to Ready and answers `PRINT 6*7` with 42; the `[sc3000]` SF-7000 test
  passes. Regenerated the `sc3000` firmware row in `docs/firmware.md`, updated docs, README and notice. Next:
  final builds, full ctest, report.
- 2026-12-14 final checks: built `vitrine_tests`, `vitrine_cli` and the `vitrine` GUI target (exit 0); `[sc3000]`
  (15 tests, 16,225 assertions), `[allcores]`, `[osk]`, `[firmware]` pass; the ctest subset for SC-3000 with the
  shared OSK, allcores, firmware and debugger tests is 19/19. The full `ctest -j 3` was stopped by the 10-minute
  command limit at test 279 of 1,498 with no failures (other cores' slow local tests). CLI 600-frame dumps: 9.996 s
  (60 Hz) and 11.942 s (50 Hz) of audio; PNGs checked for BASIC NTSC/PAL, Girl's Garden, Othello, Terebi Oekaki and
  SF-7000 Disk BASIC. Work is ready for review; open items are in `docs/sc3000.md` §10.
