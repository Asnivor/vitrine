<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# FM-7 work log

- [x] 1. Read references, register core, map both 6809s and boot F-BASIC.
- [x] 2. Keyboard, lamps and bindings, PRINT test.
- [x] 3. Raster, border, palette and BASIC drawing.
- [x] 4. PSG, beeper and timing.
- [x] 5. T77 deck playback and recording.
- [x] 6. MB8877, two drives, boot and write-back.
- [x] 7. NEW7 firmware and checks.
- [x] 8. AV paging, video, ALU and OPN.
- [x] 9. Debug, replay, media checks, documentation and regression suite.

Expected edits in src/cores/fm7 (including tests), registry.cpp and CMakeLists.txt, src/devices/storage/tape/formats/t77,
devices and tests CMake, frontend app.cpp and ui.cpp, ui/theme.rcss, docs/{README,fm7,fm7-progress}.md, THIRD-PARTY-NOTICES.md and licenses/.

Read CLAUDE, common brief and style. Next study contracts and reference cores. No code or builds yet.
Checked pc88, x1, Dragon, contracts and MAME. sha1sum tests/data/local/firmware/fm7/* passed. Local sets predate MAME's combined boot chip. Use split 512-byte banks, NEW7 shares C and BASIC boot, AV BASIC hash matches NEW7. Both CPUs 2.016 MHz, 128 cycles × 262 lines. Next implement buses, CRT and keyboard together to check boot.
- [x] Added notices, keyboard encoder/layout, core declaration and frontend style. Not linked yet. Next video and maps. Correction to initial assumption about banks applies to local dumps only.
- [x] video.h/.cpp now cover digital and AV rasters, two pages, scroll, compare, logical writes and line drawing. Awaiting first build with machine. Next wire 6809 links and sound.
- [x] T77 reader, README and Catch case registered, pending build. Using MAME's 110250 Hz and CSW export. Next assemble core with PC-88 media queue pattern.
Assembling fm7.cpp (not yet added). Dual instruction scheduler counts each link's bus cycles. AV uses YM clocks for StereoSynth with carried CPU fraction. Next finish I/O, media and services.
- [x] Registered fm7.cpp with dual buses, media, sound, AV maps, debug and states. About to run ninja-wt.cmd fm7 vitrine_tests for first compile and T77 check. Boot untested.
- [x] ninja-wt.cmd fm7 vitrine_tests 0 (two narrowing sites to clean up), --list-tags 0, [fm7] 0 (T77 5 assertions). Running chip tags including [psg], [allcores], then CLI build and dumps to check prompts.
Chip tags passed 20 cases (0). [allcores] 1, debug iterator assertion. Fixed intermediate out-of-range iterator in shared RAM reset and narrowing. Rebuilding tests and rerunning [allcores] before CLI.
Rebuild 0. [allcores] 1 at fm7 state after debugger replay. Added sound_cycle to restore mid-frame aborts. Running build and filtered [allcores] -c fm7 to isolate it, then CLI.
- [x] ninja tests 0 and [allcores] -c fm7 0 (47 assertions). Full rerun due later. Building CLI to inspect three 300-frame captures.
- [x] Phase 1. CLI build and list-cores 0. FM-7 run --frames 300 --dump build/fm7check/f.png 0, inspected Ready, 30530 bytes free. Repeating for NEW7 and AV.
- [x] Phase 7. Same CLI capture model=fmnew7 0, Ready visible. Next AV.
- [x] AV run 300 frames 0, prompt inspected. Next drive keyboard and inspect console RAM with CLI Lua, test drawings, cassette and disk.
Running CLI print.lua through 380 frames per model to inspect arithmetic, LINE and PSET. Scratch in build/fm7check.
CLI 0 but script ended at frame 338, missed PRINT during startup and lowercase caused Syntax Error. Retry with CAPS at 300, inspect last frame.
- [x] FM-7 CLI 0, inspected 42 and Console +240. LINE numeric colour gave Type Mismatch. Trying F-BASIC forms without colour and with PSET. Also checking NEW7 and AV arithmetic.
- [x] NEW7 CLI 0, inspected 42, red LINE(10,150)-(430,100),PSET,2 and white PSET(300,120). Next AV clean graphics script, then media.
- [x] Phases 2-3. AV graphics CLI 0 inspected 42, red line and white point. Next DOS drive 0 F-BASIC V3.0L10 400 frames then Xevious 600, check audio header.
- [x] Xevious --sync boot=dos --media 1=... 600 frames 0 inspected AREA 1 gameplay. Python wave 0, 479085 stereo samples at 48000 Hz (9.98094 s) nonzero. System disk 400 frames 0 only cursor. Next investigate later boot and Space Warp (41.39 s T77, BASIC name STR).
System DOS CLI 756 frames 0 still cursor. Lua trace 1 (no getregister), --state-text 0 PC FF53. DOS ROM jumps 0300, V3.0 disk sector expects 0100 and F-BASIC enabled. Trying BASIC switch as ROM FE51 loads 0100. No firmware patches.
- [x] BASIC switch V3.0 disk CLI 0, inspected DISK VERSION and drive prompt. Checking V3.3L11 DOS switch 600 frames (different boot sector).
V3.3L11 FM-7 DOS CLI 0 cursor, boot sector uses FD90/FD93 (AV MMR). Next AV DOS then V3.0 two-drive prompts.
AV DOS V3.3L11 0 cursor at 600. V3.0 BASIC 2 drives CLI 0, entered 2 then Return at file prompt, Ready 25775 free. Next test cassette with RUN and disk SAVE syntax.
SAVE to 1:TEST42 CLI 0 returned Disk Write Protected. Clear protection on in-memory drive 1 in test. Running 3200 frames headless RUN "CAS0:" for Space Warp, looking for title.
- [x] Space Warp headless 0, By STAR PACK in Console. Repeating with PNG dump for visual check. No acceleration, real waveform.
- [x] Space Warp CLI dump 0. Inspected frame 3144 title in red and green frame. Writing Catch tests for prompts, replay, graphics, TOSEC, SAVE and fresh disk load.
Core tests added. About to build vitrine_tests then run [fm7basic], [fm7disk], [fm7record] -c fm7 and [fm7game] individually for first results.
- [x] ninja tests 0, [fm7basic] 0 all 18 assertions across 3 models. Next disk readback and recording.
- [x] [fm7disk] 0 (5), V3.0 disk BASIC, SAVE 1:TEST42 and fresh load from exported D88. Next [fm7record] -c fm7.
- [x] [fm7record] -c fm7 0 (5), CSW export and LOAD. Next [fm7game] for Xevious sound and image.
- [x] [fm7game] 0 (3), replay, audio and green field. Next inspect V3.3 AV CPU state and compare boot ROM. Need AV ALU, OPN, joystick tests and disk title.
- [x] [fm7record] and [fm7disk] readback verified on FM-7. AV DOS state inspection 0 shows track 9 sector 6, sub PC DF8E waiting on D432 encoder data in CG bank 3. Adding AV encoder command support.
Added AV encoder handshakes, scan codes, repeat, screen and RTC latch. About to rebuild CLI and recheck V3.3L11 DOS path.
- [x] AV DOS V3.3L11 succeeds. ninja CLI 0, 600 frames 0, inspected DISK VERSION drive question. Next type there, check Tetris for title.
- [x] AV DOS CLI 0, Version 3.3 Level 11 printed 42. Next Tetris DOS FM-7 600 frames.
Tetris DOS CLI 0 blank at 600. Trying 1942 700 frames. Xevious already reaches gameplay.
- [x] Phase 6. 1942 DOS FM-7 CLI 0 inspected 700-frame title and player menu. Next add AV DOS, ALU, sound and waveform coverage and review timing.
Three priority models reached prompts and both disk boot paths work. Trying optional FM-8 (MAME 4.9152 MHz / 4 main, normal display, no PSG). AV40SX deferred, needs separate extended video hardware.
FM-8 declared with 4 hashes checked above. Running CLI build and capture with CAPS, arithmetic and graphics.
- [x] FM-8 CLI build 0, graphics script 0, inspected at 300 and 566, MICRO 8 BASIC 1.0 Ready, 42, red line. Extending tests including cassette.
Added AV DOS, line, palette, pad, FM and beep tests. Extended Space Warp, CSW and BASIC across four models. Building tests and running [fm7] to find coverage gaps.
- [x] Phases 4, 5 and 8. ninja tests 0, vitrine_tests "[fm7]" 0, 82 assertions / 10 cases, 225 s. Includes four Space Warp loads, CSW round trips, AV FM, controls, line and palette. Next code review, docs, final ordered regression.
Before final regression, trying MAME-listed Dragon Buster AV D77 850 frames to check a game with the AV hardware.
- [x] Dragon Buster FM-77AV DOS CLI 0 inspected title, animated flames and player menu. Reviewing register names, scheduling and key bindings.
Review changes in fm7.cpp include YM timer deadlines, reset and D500 mapping. Keyboard bindings and synthetic bus/keyboard case added. Next build and [fm7bus] before full run.
- [x] ninja tests 0 and [fm7bus] 0 (106 assertions). Next document all models, limitations and decisions (#40), rerun [fm7] then chip, allcores, CLI and CTest.
- [x] docs/fm7.md and index decision 40 added. Running final ordered [fm7], chip and [allcores] groups, CLI build and four captures, then CTest. Test build already 0 after last edits.
- [x] Final [fm7] 0, 188 assertions / 11 cases. Running shared device group with [psg] as AY tag.
- [x] Chip group 0, 2345 assertions / 20 cases. Running full [allcores] to confirm debugger replay.
- [x] Full [allcores] 0 (2397 assertions). Rebuilding CLI and rerunning list-cores and 300-frame model captures.
- [x] CLI build and list-cores 0. Four final 300-frame dumps 0, inspected Ready on all four. Next remove only build/fm7check and run full CTest.
Recursive cleanup command blocked. Removed named scratch files then empty directory (0). git diff --check 0. About to run ctest --test-dir build/win-msvc-debug -j 4 per task for full regression.
- [x] CTest -j 4 exit 0 in 4089.79 s, 1723 passed, one ffmpeg writer skip, no failures. Final scope and remaining limitations in fm7.md. No outstanding builds or captures.
