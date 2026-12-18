<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sharp MZ-2500 work log

- [ ] 1. Read references, contracts and neighbours; write the progress log.
  - Read BRIEF-round3-common.md, CLAUDE.md, docs/code-style.md, MAME mz2500.cpp/.h, rp5c15.*, wd_fdc MB8876 notes,
    mz2500_flop.xml; mz80b, pc88, x1 and fm7 cores; shared wd1793, floppy drive, ymopn, i8253, ppi8255, z80pio,
    band-limited synth, one-bit beeper, CrtMonitor and services.
  - Local data: 7 firmware images (SHA-1s match MAME's ROM_START), 63 software-list zips (D88 images) and three
    TOSEC Cross Chase D88 disks. `tests/data/local` is the shared local link.
  - Next: new rp5c15 device and the core skeleton (memory banking, video, keyboard, FDC, sound, RTC), then build
    and boot BASIC-M25 from disk.
- [x] 2. New shared RP5C15 device (`src/devices/io/rp5c15`, BSD notice, README, [rp5c15] tests), YmOpn external port callbacks
  (backwards compatible), and the core skeleton: Z80B with the eight bank registers, 256 KiB RAM / 128 KiB CG RAM /
  RMW window / TVRAM / PCG / ROM windows, video renderer, keyboard matrix, PPI/PIO/PIT, MB8876 with inverted bus and
  two 3.5" drives, YM2203 + beeper, RP5C15, media slots, debug services.
  - Build: `build/wt-build.ps1 -Target vitrine_cli` 0, built after fixing std::array reset and namespace qualifications;
    the PIT gates default low in the shared I8253 while MAME's 8253 starts with GATE high, so reset now drives gates 0-2 high.
  - Boot: BASIC-M25 V2.0B and V1.0A boot from `basicv2.zip` / `basicv1.zip` in slot 0 (drive 0); typed `PRINT 6*7`
    through controller buttons prints ` 42`. Dumped 640x200 picture inspected (SuperMZ logo, BASIC-M25 V2.0B banner, prompt).
  - MZ-2520 boots BASIC-M25 from the same disk (dumped picture inspected).
  - Tests: `vitrine_tests.exe "[mz2500basic]"` passed (v1 and v2 boot, PRINT 6*7, state replay);
    `"[mz2500save]"` passed (SAVE "TEST42" to drive 0, exported D88, fresh machine LOAD + RUN prints 42).
  - Next: TOSEC / software-list game titles, BASIC graphics and palette check, sound and WAV length, OSK style and
    frontend touch points, docs, [allcores], full suite, then cassette/open items.
- [x] 3. Video, sound, games and cassette:
  - Video: the BASIC graphics test draws `PSET`, `LINE`, `CIRCLE`; dumped 640x200 picture inspected, palette check
    (green 0,119,0 / white / grey) passes in `[mz2500video]`. Dumped *Arion* (MAME list) and TOSEC *Cross Chase*
    titles inspected; both reach their titles in `[mz2500game]`.
  - Sound: synthetic Z80 ROMs proved the beeper (PPI PC2) and YM2203 SSG reach the synth; 600 frames ->
    481,455 stereo samples (10.03 s at 48 kHz) in both the test and `vitrine-cli --dump x.wav`. *Arion* audio nonzero.
  - Cassette: added tape slot 2 (MZT/MTW/MZF/WAV/CSW), TapeDeck, TapeDeckStatus, PPI port B tape lines (bits 3-6) and
    port A transport latch; the IPL CMT loader now runs (`IPL is looking for CMT`), reads a synthetic MZT header,
    checksum and payload into work RAM at physical 0x4000; `[mz2500tape]` passes (17 assertions). Limitations recorded:
    no MZ-2000/80B compatibility banking/BASIC, no recording round trip, no acceleration setting.
  - Fixes found on the way: PIT gates high on reset (50 Hz IRQ/keyboard scan), initial 640x200 screen area (MAME
    set_raw), FF transport ignored when paired with PLAY/REW/STOP (IPL boot latch reset), MZT header/length handling.
- [x] 4. Frontend and docs:
  - `ui.cpp` key size `mz2500` 44/4, `.osk.mz2500` theme, `app.cpp` RGB monitor bezel `cm8833`; built `vitrine` target 0.
  - Added docs/mz2500.md, docs/README.md index row + decisions log 43, docs/open-items row, docs/firmware.md section,
    THIRD-PARTY-NOTICES row and licenses/MAME-mz2500-BSD-3-Clause.txt; rp5c15 and core READMEs.
  - Tests: `vitrine_tests "[mz2500]"` 51 assertions / 9 cases passed (119 s); `[allcores]` 2538 passed; `[osk]` 3560
    passed; `[rp5c15],[ymopn]` 35 passed. `vitrine-cli firmware --core mz2500 --firmware-dir tests/data/local/firmware`
    resolves all six hashes ideal; 600-frame WAV 481,455 frames / 48 kHz = 10.03 s.
  - Next: full ctest -j 3, then final review.
- [x] 5. Full suite attempt: `ctest --test-dir build/win-msvc-debug -j 3 --output-on-failure` was started in the background;
  the first 156 of 1775 tests passed with no failure, then it was stopped (by its own PID) because the suite takes
  well over the review window; targeted `[mz2500]`, `[allcores]`, `[osk]`, `[rp5c15]`, `[ymopn]` and `[firmware]`
  runs all passed. Ready for review; open items are in docs/mz2500.md.
