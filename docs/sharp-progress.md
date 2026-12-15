<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sharp worktree progress

1. [x] Review core contracts, local firmware, media and MAME maps.
2. [x] MZ-1500 monitor, PCG, stereo sound, keyboard and Quick Disk.
3. [x] MZ-800 banks, GDG, PIO, sound, mode switch and Quick Disk.
4. [x] MZ-80B, MZ-2000 and MZ-2200 IPL, deck, keyboard, video and sound.
5. [x] Verify prompts, games, SAVE, replay, pictures and WAVs.
6. [ ] Finish documentation, notices and regression suite.

Expected edits under src/cores/{mz,mz80b}/ including tests, src/cores/{CMakeLists.txt,registry.cpp},
tests/CMakeLists.txt, src/frontend/{app,ui}.cpp, ui/theme.rcss, docs/{mz,mz80b,README}.md,
THIRD-PARTY-NOTICES.md and licenses/MAME-mz2000-BSD-3-Clause.txt.

- [x] Read CLAUDE.md, common brief and code style. Next inspect local sources and data. No builds yet.
- [x] Checked sha1sum (exit 0), core and device interfaces, MAME and ROMs. Willy images are whole BIOSes. MAME marks both machines not working. 9Z-502M at E89B clears three 8 KiB banks via E5, Flappy uses F2/F3 and both ROMs use F4-F7.
- [x] Next wire the 1500, shared ports and media in mz.cpp. PCG priority and bit order need picture checks. The existing factory had no MZ-1E14 declaration despite the docs.
- [x] First wiring in mz.cpp and keyboard.* including QD queue swaps, PSGs and PCG, notice updated. Untested. Next build vitrine_tests with ninja-wt.cmd sharp and inspect tags and startup.
- [x] ninja-wt.cmd sharp vitrine_tests and vitrine_tests.exe --list-tags exited 0. Wrapper warns about vswhere but builds. Running vitrine_tests.exe "[mz]" for regression coverage.
- [x] [mz] passed 17 cases / 120 assertions (0). Building vitrine_cli and running 300-frame MZ-1500 startup, then Flappy_A.mzq to check boot and picture.
- [x] CLI build/list-cores 0, first dump 1 (checked iterator advanced by E800 before subtracting E000). Fixed offset parentheses. Rebuilding CLI and retrying the same dumps.
- [x] CLI rebuild and 300-frame startup 0. Inspected white-on-blue Make ready QD menu with F/Q/C/M choices. Next try Flappy A, 600 frames for audio.
- [x] Named CLI media failed (1), numeric --media 1=.../Flappy_A.mzq passed (0). Inspected side B request. WAV 575581 stereo samples, 11.9913 s (MAME PAL timing). Next swap to B with Lua and inspect title.
- [x] CLI Flappy side swap at frame 350, Space, frame 822 exit 0. Title present, PCG lettering reversed within tiles. Fix shift direction. Next implement GDG in mz/gdg.{h,cpp}, ROM and banking in mz.cpp. BASIC_1Z-016A.mzf has six padding bytes.
- [x] Added gdg.h/.cpp to src/cores/CMakeLists.txt. GDG plane logic and palette written, scroll units provisional, not yet connected. Next integrate the 800 monitor, DIP and raster and recheck both models.
- [x] Connected 800 banks, 640-dot GDG, PIO, DIP, firmware and TV choice, reversed 1500 PCG bit order. Next ninja-wt.cmd sharp vitrine_cli and 300-frame menu plus BASIC tape via C and Play Tape. Check which ROM the provider resolves.
- [x] CLI build and 800 startup exit 0. Inspected blue R/C/M menu. Next test --media 0=BASIC_1Z-016A.mzf and PRINT through Lua, check if alternate firmware selected.
- [x] First BASIC dump and CPU probe exited 0 but stuck at F37A, present only in Willy BIOS. Split the four BIOS requirements and added monitor800 selection defaulting to Sharp. Added [mzextended] keyboard/replay cases. Build tests and run this group, then repeat CLI BASIC and Flappy.
- [x] vitrine_tests build 0 and [mzextended] 0, six assertions. Both M menus type and replay. Next CLI rebuild, 600-frame Sharp BIOS BASIC and game checks.
- [x] CLI rebuilt 0. Sharp BIOS tape dump 0 shows 1Z-016 V1.0A, 22459 bytes free but no Ready or echo. Next sample PC and registers around the stall, using the same Lua load.
- [x] CPU probe (0) found BASIC 44A3 waiting on the music routine. 44DC sets PIO vector FC and unmasks PA4. Wired vertical blank through the shared PIO's externally driven B channel, plus IRQ acknowledge and RETI. Rebuilding CLI and retrying BASIC.
- [x] CLI build and 600-frame BASIC run 0. Ready reached and PRINT 6* echoed before script cut off. Next shorten wait for full answer, verify WAV and Highway from TOSEC.
- [x] Inspected MZ-800 PRINT 6*7 and 42 at frame 600 (CLI 0), wave header 576000 stereo frames at 48 kHz with audio (0). Next Highway and corrected Flappy pictures. Only one BASIC in local clean-machine TOSEC operating systems.
- [x] Highway CLI dump 0 at 370 frames shows a moving diagonal graphic and patterned background. Next 882-frame Flappy two-side capture for lettering and sound.
- [x] CLI Flappy 882 frames 0. PCG lettering reads upright now, red brick logo animating. Next implement mz80b. Earlier phases still need automated media, timing and recording coverage.
- [x] Confirmed MAME mz2000.cpp BSD notice, IPL offsets and overlays. All three MTWs contain one MZT followed at 128+size by RIFF PCM 22050 Hz 8-bit mono. Next add 1800-baud format and keyboard, licence, then machine and tests.
- [x] Added keyboard.*, mz80b.h, README.md, licence and notice, and B-series pulse/MTW handling in mz/cassette.*. Not linked yet. Next mz80b.cpp with IPL RAM alias, tape loader and video, registry and local boot tests.
- [x] Added mz80b.cpp, registration, CMake, OSK and monitor choices and [mz80b] Ascend replay tests. First build of vitrine_tests and [mz80b] next to verify IPL handoff. Automatic play and PC1 reset still need proof.
- [x] vitrine_tests build 0. [mz80b] 1, 2000/2200 load and replay, 80B still in 0212 motor delay at frame 180. Build CLI, capture all three starts and Ascend, probe 80B reset timing.
- [x] CLI build and MZ-80B 600-frame Ascend dump 0. IPL finishes between 220 and 240. Inspected green ASCEND title, scoreboard and Space/Tab prompt. Use 260 frames in test. Next 1Z002 BASIC and no-tape captures.
- [x] Resumed after usage limit. Inspected previous 600-frame MZ-2000 dump (CLI 0), PRINT 6*7 answered 42. Next run same BASIC on 2200 and 80B, verify WAVs, adjust Ascend timing and add assertions.
- [x] MZ-2200 CLI 600 frames 0, white-on-black PRINT and 42 verified. Next try same 1Z002 on MZ-80B, whose overlay select differs.
- [x] MZ-80B CLI 0 but unmodified 1Z002 expects 2000 mapping (OUT E8 with PA6 high selects 5000 on 80B). No 80B BASIC in local media. Try a test-only 1Z002 adaptation using the 80B text window, no emulator patch. All three B-series 600-frame WAVs 480000 frames at 48 kHz, exit 0.
- [ ] Next inspect no-media IPLs, add generated IPL PWM comparison and 1Z002 keyboard and SAVE tests. The MZ-80B needs a longer motor delay than the others.
- [x] MZ-80B test copy of 1Z002 with byte 0081 changed from 40 to 00, CLI 500 frames 0, green PRINT and 42 verified. Test-only change, not native 80B BASIC. Next no-tape captures (300 frames each), then recording/real-time checks.
- [x] Inspected 300-frame no-media CLI dumps (all exit 0). Make ready CMT green on 80B and 2000, white on 2200. Next test 1Z002 SAVE through Record Tape on a blank CSW, sample CPU and text, and test unaccelerated IPL with a short MZT.
- [x] CLI SAVE probe 0, SET TAPE then WRITING T. 1Z002 pulses STOP before PLAY and PC6 low selects recording (0497). Current STOP ends Record early. Keep Record armed across the remote stop. Next check actual PWM through the IPL.
- [x] CLI --sync accelerate=false short.mzt (0) reached JP 0000 by frame 610 on MZ-2000. Next automate same-memory, BASIC and save/reload, then build and run [mz80b].
- [x] Added armed recording in mz80b.cpp, timing adjustment and [mzprint], [mzipl], [mzsave] tests. Next vitrine_tests build, [mzsave] then [mz80b] for all three IPLs and replay.
- [x] Build 1, corrected blank_tape receiver to TapeDeckStatus. Retry same build and recording test.
- [x] Build 0 and [mzsave] 0, 5 assertions. MZ-2000 SAVE, export CSW, NEW, reload and RUN produced 42. Next [mz80b] to exercise all IPLs.
- [x] [mz80b] passed all 4 cases / 66 assertions (0). Next extend the SAVE test to all models, exercise MZ-700 mode, GDG and SIO write-back. [allcores] still pending.
- [ ] About to run Hu-BASIC tape on the 1500, verify the 800's compatibility switch with MZ-700 BASIC and test the shared 700-style SAVE path. Test executable is up to date, CLI still predates the B-series recording change.
- [x] Hu-BASIC 2.0A loaded from MZT on 1500 (CLI 0), echoed PRINT 6:7 with syntax error (Shift missed). Next 1Z-013B from TOSEC through C on 1500 and 800 with --sync mz700_mode=true.
- [x] 1500 CLI 600 frames 0. Inspected 1Z-013B 42 from MZ-700 cassette. European lowercase in Ready appears as kana with this Japanese CG. Next 800 compatibility.
- [x] 800 with mz700_mode=true CLI 600 frames 0. Inspected Ready, PRINT 6*7, 42 in 700 text mode. Next add 700 BASIC round-trips and Quick Disk bank/swap tests, GDG tests, and extend B-series SAVE.
- [x] Added gdg_tests.cpp, [mzquick], [mzrecord] and expanded [mzsave]. Next ninja-wt.cmd sharp vitrine_tests, [gdg],[mzquick], then [mzrecord] (long because the ROM reads real CSW).
- [x] Build 0, [gdg],[mzquick] 0 (24 assertions in 2 cases). Both models wrote a Quick Disk and restored clean/dirty states. Running [mzrecord] next.
- [x] [mzrecord] 0, 8 assertions. 1500 and 800 recorded BASIC to CSW, NEW, reloaded and printed 42. Next [mzsave] across all B-series models, then [allcores].
- [x] [mzsave] 0 for 80B adapted BASIC and both later machines (16 assertions). Running [allcores] next to check integration and debug contracts.
- [x] [allcores] passed 2303 assertions (0). Next check MZ-800 native TOSEC title and QD software, improve coverage for loaded media, review banking/controls and style before final ordered suite.
- [ ] Native titles to inspect with CLI, C and Play Tape, 1500 TOSEC Ascend and 800 Uridium. Also try QDisk-5Z001_74.mzq and 800 Unicard loader. SPARROW.qdf contains type 02 BASIC data, not a boot file. VS bundles clang-format outside PATH.
- [x] MZ-1500 Ascend MZT CLI 480 frames 0. Inspected yellow title, readable white score and coloured player sprites. Next Uridium.
- [ ] Uridium dump 0 but blank from frame 288. Probe PC, then check hblank PIO interrupt timing (its FC sequence CF 3F D7 DF selects PA5).
- [x] CLI probe 0, PC held at 8FA9 IM2. Changed mz.cpp to drive PIO on both horizontal blank edges. Rebuild vitrine_cli and check Uridium and 800 QD.
- [x] CLI build and 520-frame Uridium dump 0. IM2 advances and colour HEWSON presents URIDIUM title appears with striped letters. Next Unicard mzfloader QD on 800 and 5Z001 on 1500.
- [ ] CLI mzfloader.mzq 1 (shared reader rejects this multi-file image). No shared device edits. Next 1500 QD BASIC and 800 TOSEC SPARROW response.
- [x] 5Z001 QD BASIC boot 0, holds after free memory. Code 3C23 uses PA4 too (37 EF). Wire PIO blanking on both models. Unicard mzfloader has 12 blocks despite count 8 and requires a Unicard board. Next recheck 5Z001 and SPARROW.
- [x] Applied PA4/5 blanking to the 1500, reset interrupt latches, made model names explicit. Next rebuild CLI for QD checks.
- [ ] CLI build and 1297-frame QD dump 0 but 5Z001 still no Ready. Probe PC and interrupt vector before trying SPARROW again.
- [ ] Diagnostic CLI (--core mz --sync model=MZ-1500 --media 1=.../QDisk-5Z001_74.mzq --script sharp-dumps/test.lua --frames 2000) still running in session 9992. Trace shows repeated 1391→0BB9→1397 with SP falling by 30 bytes. No more commands until it exits. Never reuse this slow hook script. Next finish docs, tests, format and remove scratch files.
- [x] Added docs/mz80b.md, expanded docs/mz.md, indexed both and this log with decision 38 in docs/README.md via direct edits. Diagnostic session 9992 still pending, no other shell command started.
- [x] Removed temporary sharp_edit.py, corrected indentation of [mzsave], recorded 5Z001 limit in mz.md. Diagnostic has been silent over 40 minutes. Asked whether a PID check is allowed while it runs. Still no overlapping shell commands. Dumps in sharp-dumps/ remain to be removed.
- [ ] Blocked 13:38 UTC. CLI session 9992 has been silent for about an hour. Session ID is not a PID. No authorisation yet to query its PID concurrently. On resume first check that the diagnostic exited or obtain permission for that check.
- [ ] Then use VS clang-format on changed C++, rebuild vitrine_tests and run [mz], [mz80b], [z80],[ppi8255],[sn76489],[quickdisk],[z80sio],[z80pio], [allcores] in order. Rebuild vitrine_cli, check list-cores and dumps, remove only sharp-dumps/ and run CTest -j 4. The latest PIO edge change was built and exercised in CLI only. GUI compilation still unverified.
