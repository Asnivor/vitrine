# TI-99/4A progress

1. [x] TMS9900, disassembly and instruction tests in src/devices/cpu/tms9900/, src/devices/CMakeLists.txt and tests/CMakeLists.txt
2. [x] Console bus, GROM, 9901, video and models in src/cores/ti99/, src/cores/CMakeLists.txt and device folders
3. [x] Keyboard, joysticks, ui/theme.rcss and local BASIC test
4. [x] Command modules, RPK, TOSEC parts and Mini Memory
5. [x] 32K expansion
6. [x] PSG and speech (working host interface and ROMs, TMS5200/CD2501E tables added to the shared device 2026-12-21)
7. [x] Disk card, drives and images in src/cores/ti99/ using existing src/devices/storage/floppy/
8. [x] Cassette
9. [x] States, save RAM and determinism
10. [x] Launcher, docs/ti99.md, docs index, device READMEs, THIRD-PARTY-NOTICES.md and licenses/ if porting, regression tests

## Checkpoints

Reading repository rules and references first. No code or checks yet. Use ninja-wt.cmd ti99 vitrine_tests only for test builds, sequential commands, no network or git writes.

- [x] Read rules and style, reviewed TI manual table 3 and neighbour device layout. tms9900.h declares CPU, Link and named opcodes. Unregistered until execute.inl, tms9900.cpp and tests exist. Next implement flags, decoding and listing from TI documentation.

- [x] tms9900.cpp has common decode, debugger text, flags, jumps and state. Still unbuilt. Next implement execute.inl with table 3 clocks and bus transfers.

- [x] execute.inl implements all instruction groups, reset, LOAD and interrupts. DIV timing estimated within 92–124 clocks (manual p.28 does not give algorithm), nested X capped at 256. Next register sources, add manual vectors and build.

- [x] CPU README, CMake and tests added. Formatting then running cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd ti99 vitrine_tests (called build below) for compiler diagnostics, then ./build/win-msvc-debug/tests/vitrine_tests.exe "[tms9900]" (tags below use this executable). No core registered yet.

- [x] First build exit 0 (vswhere warning nonfatal). Running CPU vectors next.

- [x] [tms9900] exit 0, 80 assertions / 2 cases. CPU checkpoint passes. Remaining CPU accuracy questions include DIV timing and exact sub-instruction bus order. Starting console integration and local boot test.

- [x] ti99.h factory declared. Reviewed 9901 pin map (Console and PEB Technical Data pp.10–11), matrix wiring against ti99_4x.cpp, MTX/MSX frame and firmware APIs. Next ti99.cpp, including PSG and 32K while mapping the bus. No ported code.

- [x] Get-FileHash -Algorithm SHA1 exit 0 for all 11 planned dumps, hashes match. console.h declares board, debugger domain and timing. Next implement console.cpp. Not yet registered.

- [x] console.cpp staged with 16/8-bit map, GROM latch, 9901 timer/matrix/IRQ, VDP, PSG, RAM and state. Not built yet. Next Core wrapper, registration and boot tests. Check timing, pin polarity and GROM wrap on ROM runs.

- [x] ti99.cpp adds factory, settings, firmware declarations, input, debugger, state and frame loop. Staged, not compiled. Next CMake, registry and local title test then build.

- [x] Registered factory, library and initial VRAM title test. Formatting then build to diagnose first integration, [ti99] to inspect NTSC title.

- [x] First complete console build exit 0. Running [ti99] for NTSC title.

- [x] [ti99] exit 0, 3 assertions, ROM draws PRESS prompt at 180 frames. Next type PRINT 6*7 via controller on NTSC/PAL/QI, replay state and add UI style.

- [x] Added UI key sizes, TV bezel and .osk.ti99 styling, three-model controller and save/replay test. Running build then [ti99] to check BASIC and states.

- Build exit 0. Running [ti99] on local firmware.

- [x] [ti99] exit 0, 15 assertions / 2 cases. NTSC, PAL and QI answer PRINT 6*7 with 42 and replay the same digest from before Enter. Next cartridge formats, slot and TOSEC tests.

- [x] Inspected local ZIPs with Python zipfile (exit 0). XB v110 has C,D,G and alternate [h] G in one zip. Editor, Mini, Parsec and Invaders have G and C split across two zips. cartridge.h declares sockets and bank. Next implement cartridge.cpp and MediaBay.

- [x] cartridge.cpp staged, with CDG bundle, RPK standard/paged/Mini sockets, 2-bank latch and SRAM. Next connect board, MediaQueue and SaveRam. RPK untested.

- [x] Wired cartridge slot, save RAM and queue state. Added TOSEC tests using host::read_media_files. Formatting, build then [ti99][modules] to verify menu and selection.

- Build exit 1, missing map include in cartridge.cpp. Added include and rebuilding for module tests.

- Rebuild exit 0. Running [ti99][modules] with successes printed to check actual prompts.

- [ti99][modules] exit 1, 25/26 assertions. XB menu correct, startup actually shows * READY * without product name. Inspecting other screens with -s before tightening checks.

- [ti99][modules] -s exit 1 confirmed Parsec prompt and Mini Memory is choice 3 (2 is Easy Bug). Tests now exercise XB calculation, Mini save RAM and Parsec prompt. Rebuilding and rerunning module tests before speech.

- Build exit 0. Running [ti99][modules] for five real modules.

- [x] [ti99][modules] exit 0, 32 assertions. Five titles selectable, XB returns 42, Mini RAM survives eject, Parsec prompt. Editor and Invaders only checked menu transition. Next speech using shared 5220 and 6100. No 5200 coefficient set in local refs, document approximation.

- [x] Wired optional 640 kHz speech, READY, both ROMs and synth state. Added synthetic bus tests for waits, timer, expansion and speech chip selection. Formatting then build and [ti99] to verify regressions.

- Build exit 0. Running [ti99] with speech enabled by default.

- [x] [ti99] exit 0, 58 assertions / 4 cases including speech serial readback and expansion on/off. Speech audio in games not verified. Starting disk card and local DSK tests.

- [x] disk.h staged. Local ZIP survey found 1264 90K images and 107 180K, including 13 Extended Basic Games with program LOAD. Reuse WD1793 in FM, inverted data, 3 mechanisms. Next implement V9T9/PC99 conversion and card timing in disk.cpp.

- [x] disk.cpp staged, FM sector conversion, CRU and inverted WD register bus, queues and V9T9 write-back. Next wire console and drive slots, verify XB auto-start DSK1.LOAD. PC99 normalises tracks, no MFM.

- [x] Console maps DSR/CRU, MediaBay drives and activity. Disk defaults off, requires both ROMs. Added [ti99disk] test for XB startup and real DSK1.LOAD. Formatting, building then testing.

- Disk build exit 0. Running [ti99disk] -s to inspect the program screen.

- [ti99disk] -s exit 1 but real DSK1.LOAD booted to DISKETTE MENU / DISK? (1-3), 4 steps. Replaced guessed GAME text and added disk selection replay. Building and checking [ti99disk].

- Rebuild exit 0. Checking disk replay now.

- [x] [ti99disk] exit 0, 5 assertions. Real XB DSK1.LOAD and state replay pass. Write-back and PC99 still need coverage. Next CS1.

- [x] cassette.h staged. Use shared TapeDeck at 3/3.5 MHz ratio, play armed on insertion, remote motor P6, output P9 and input P11. Next cassette.cpp, slot and test recording from BASIC.

- [x] cassette.cpp transport, buttons, CSW recording and state added. Next connect CRU and MediaBay. Verify with SAVE CS1 and OLD CS1.

- [x] CS1 pins, service and MediaBay connected. Added [ti99tape] test to record 100 PRINT 12345 via SAVE CS1, insert CSW into fresh machine, OLD CS1 and RUN. Formatting then build and test.

- Build exit 1, missing array header in cassette.h. Fixed and rebuilding.

- Rebuild exit 0. Running [ti99tape] to exercise both ROM routines.

- [ti99tape] exit 1. Screen showed lowercase save cs1 and I/O ERROR 60. Shift letters for uppercase device name and retry build + [ti99tape].

- Build exit 0. Retesting [ti99tape] with uppercase CS1.

- [ti99tape] exit 1. SAVE stayed at PRESS CASSETTE RECORD, 37-byte recording, OLD reached READING. Allow 90 frames at prompts. Rebuild then rerun.

- Build exit 0. Checking [ti99tape] prompt timing.

- [x] [ti99tape] exit 0, 6 assertions. Uppercase CS1 and 90-frame prompt waits fixed test. Recorded 100 PRINT 12345 and fresh OLD CS1 / RUN printed 12345. Next [allcores] diagnostic before remaining coverage and docs.

- [x] [allcores] exit 0, 1128 assertions. Next review timing, service hooks, media model and add RPK, FM write and CPU boundary coverage before final suite.

- Corrected RAM hook filtering, interrupt and disk wait callbacks, RPK paged12k fixed lower ROM. Next synthetic RPK, sector write-back and speech command tests. Not yet rebuilt.

- Added RPK miniz fixture and inverted DSK3 side 1 Write Sector test. Formatting then build and targeted tests to validate the fixes.

- Build exit 0 (C4456 bytes shadow in cartridge.cpp, rename next). Running TI RPK*,[ti99write].

- [x] TI RPK*,[ti99write] exit 0, 11 assertions / 2 cases. Fixed shadow warning. Added second SHIFT, GROM clock waits, destructive address read and upper 2K OR. Formatting, building and running [ti99] to check slower timing, GROM and Parsec speech writes.

- Build exit 0. Running [ti99] for full core regression after GROM clock changes.

- [x] [ti99] exit 0, 84 assertions / 8 cases, including Parsec writes to >9400, cartridge, cassette, disk and ROM. Next improve tests and documentation then run requested checks and CLI.

- Corrected 9901 clock-mode latch versus running timer. Added timer/joystick tests, expanded CPU instruction groups, interrupt priority, reset and LOAD vectors. Formatting then build, [ti99] and [tms9900].

- Build exit 0. Running [ti99] first to verify timer changes with local software.

- [ti99] exit 0, 92 assertions / 8 cases. Next [tms9900].

- [tms9900] exit 0, 135 assertions / 2 cases. Running [tms9918],[sn76489],[tms5220] to check shared chips.

- [tms9918],[sn76489],[tms5220] exit 0, 2133 assertions / 23 cases. Running [allcores] again after hooks and keyboard edits.

- [allcores] exit 0, 1128 assertions / 1 case. Running & 'C:\Program Files\CMake\bin\ctest.exe' --test-dir build/win-msvc-debug -j 4 for full regression. No concurrent commands.

- [x] CTest exit 0 in 2801.30 s, 1198 total, 1197 passed, 1 skipped (FFmpeg odd-size x264), 0 failed. Building CLI with cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd ti99 vitrine_cli for independent determinism check.

- CLI build exit 0. Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe verify-determinism --core ti99 --frames 300 --firmware-dir tests/data/local/firmware to verify independent replay.

- [x] CLI verify-determinism exit 0 (PASS 300 frames, input seed 1). Next docs/ti99.md, docs index, final style and status checks. No code changes after full suite.

- [x] Wrote docs/ti99.md with firmware hashes, settings, loading instructions, tests and open items. Added docs/README.md index and decision. No new imported code or tables, so no new licence files. Checked file encoding and converted this log to UTF-8 LF.

- [x] Final git diff --check and git status --short --untracked-files=all both exit 0. Only expected source, test, UI and documentation changes. No git writes, network or packaging.

## Handoff

The compiled debug core and CLI pass the checks above. No open build failure. No files copied from MAME.
Next work is CD2501E filter accuracy and listening tests. The local shared Tms5220 has no 5200 mode
and the supplied TI references do not include 5200 coefficients. Parsec speech writes pass.
TI Invaders reaches a changed screen after selection but speech is unverified. Further work includes
sub-instruction timing, exact DIV, FD1771 differences, PC99/WAV fixtures, removing allocations in
optional tracing and shared recording/write paths and a visual frontend check. See docs/ti99.md.
