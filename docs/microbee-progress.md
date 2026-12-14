# Microbee progress log (2026-12-14)

- 14:30 Read the common brief, `CLAUDE.md`, `docs/code-style.md`, `docs/licensing.md`, the
  contract/services/settings headers, the existing MTX/MSX/MZ cores and the MAME Microbee driver
  (`tools/newcores/ref/microbee/mame/mbee*.cpp`, `mbee_cas.cpp`); checked the local firmware
  directory and media tree. Next: shared CRTC/WD1793 helpers and the core skeleton.
- 14:42 Added `Type::Sy6545` to `devices/video/crtc6845` (light-pen/update registers, direct
  register/status access) and `microbee/keyboard.*`, `microbee_tape.*`, `microbee/disk.*`.
- 14:50 Built `vitrine_microbee` (`scripts/build.ps1 -NoTest -Target vitrine_microbee`): PASS.
  First CLI dump was 8x1 black: CRTC registers read before BIOS init, fixed by nominal fallback.
- 14:55 mbee and mbeeic booted to their BASIC banners (image 768x313 / 864x313). Fixed vertical
  row placement using the CRTC's c4/c9 counters (was using a frame counter that drifted after
  boot); mbee/mbeeic now show the full banner and prompt with cursor.
- 15:05 `PRINT 6*7` typed through controller buttons prints `42` on mbee (amber) and mbeeic
  (colour); PC85 System Menu boots and `B` enters BASIC; `PRINT 6*7` gives 42.
- 15:15 Fixed WD2793 Force Interrupt status type and added the Microbee four-byte Read Address
  option; mbee56 boots `56k.dsk` to `MICROBEE 56K CP/M VERS 2.20`, DIR lists files; mbee128
  boots MAME's 128K shell and the TOSEC 128K `.img` after side-major raw layout support.
- 15:25 Tape: `.tap` parser added; loader acceleration initially mis-counted when an edge passed
  between polls; added the current-level check at BD52 and corrected the speed byte to header[14].
  Vexed `.tap` loads through `LOAD "VEXEDB"` to its title screen; synthetic accelerated load 55
  frames vs real-time 188 with identical memory.
- 15:35 Quickloads deferred until frame 120; Cross Chase `.bee` (mbeeic, small font) and munch
  `.com` run; `mbee56` SAVE writes the disk back.
- 15:45 Added UI touch points (`ui.cpp` key size, `.osk.microbee`, `app.cpp` TV bezel), docs
  index, firmware/licence notices, and 12 Catch2 test cases. `vitrine_tests.exe "[microbee]"`:
  all 12 passed (14975 assertions). `[wd1793]`, `[z80pio]`, `[osk]`, `[allcores]` passed.
- 15:50 CLI 600-frame dump: 768x313 PNG frames, WAV 576921 frames (12.019 s) at 48 kHz. Next:
  final code-style pass and full suite.
- 16:10 Style pass (wrapped the 120-column lines, renamed the short locals, fixed `microbee_tape.h`'s
  derived notice, removed the `(local)` marker from the synthetic `.tap` parser test) and a clean
  rebuild of the core, CLI, frontend and tests. `[microbee]`: 12 cases / 14975 assertions pass;
  `[wd1793],[z80pio],[crtc6845],[osk],[allcores]`: 65 cases / 7026 assertions pass; the host
  firmware/session/settings/input/bezel/artwork tests pass (46 cases / 3211 assertions).
- 16:15 The whole `ctest` suite (1395 separately launched tests) and the unfiltered test binary
  were started and had not finished after 10 minutes, so they were stopped (only the test process
  we started, by PID); the core's and the shared devices' suites above all pass. Left for the
  integration pass.
