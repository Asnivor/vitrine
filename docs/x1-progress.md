# Sharp X1 progress

1. [x] Read CLAUDE.md, common brief, style, peer cores and local references.
2. [x] Shared floppy formats and licences (src/devices/storage/floppy/formats/d88, licenses, THIRD-PARTY-NOTICES.md, CMake files).
3. [x] Machine, firmware, video and IPL (src/cores/x1, registry, src/frontend/app.cpp).
4. [x] Sub-CPU, keyboard, joysticks, OSK, sound and disk BASIC.
5. [x] Cassette formats, transport, BASIC and recording.
6. [x] Turbo video, DMA (src/devices/io/z80dma), CTC and SIO.
7. [x] States, debug services, local software tests and screenshots.
8. [x] docs/x1.md, docs index, final verification and cleanup.

Started. Next read rules. FM expansion, twin, SASI and Z extensions deferred.

- [x] 1. Read rules, licensing, core contract, peer implementations and reference headers. MAME wd_fdc.cpp confirms MB8877 uses FD179x timings and non-inverted bus. Next implement shared disk codecs. Use the task's build wrapper and CTest -j 4 as explicitly specified.

Added licence texts and notices for the six reference sources. Disk code next, no build yet.

sha1sum (0) verified 15 dumps. Both turbo sets share the same font and kanji hashes. Writing d88.h/.cpp, tests and registration.

Shared D88/2D readers and writers, README and synthetic round trip registered. Running ninja-wt.cmd x1 vitrine_tests then [x1] to check track capacity and conversion.

- [x] 2. ninja-wt.cmd x1 vitrine_tests 0 (vswhere warning), vitrine_tests [x1] 0, 5 assertions. Next adapt MZ core service plumbing and study X1 ports.

Implementing sub_cpu.h/.cpp first. MAME x1.cpp uses active-low E6 modifiers, E3 game masks and automatic E6 on keyboard interrupt. Turbo IPL is 32 KiB.

Created x1.h factory declaration and sub_cpu.h. Next implement the command protocol and key layout, not registered yet.

sub_cpu.cpp implements E3-EF, stored timer slots, keyboard and joysticks. Pending integration. APSS currently skips blocks, no scheduled recording IRQ or midnight date advance. Next tape codec and video.

cassette.h/.cpp read packed old/new TAP and tentative CAS run lengths, delegate WAV/CSW. APSS splits at four seconds of constant level. Next build screen and bus in x1.cpp.

Writing video.h/.cpp. Use 262 raster lines with 640 active dots, sample turbo double scanlines into the same CRT initially. PCG addressing depends on beam position.

video.h defines CRT interface and RAM domains. Implementation next.

video.cpp implements CRTC registers, scanline mixing, turbo font and JIS reads, PCG and GRAM. No build yet. Next integrate CPU, audio, drives, state and debug services in x1.cpp.

x1.cpp now integrates Z80, PPI, AY, WD1793, video, cassette, input and state with the MZ service pattern. Still unbuilt. Next register core, frontend and local tests.

Registered library, factory, TV bezel, keyboard skin, IPL replay and disk BASIC tests. Running ninja-wt.cmd x1 vitrine_tests for first integration build.

First integrated ninja-wt.cmd x1 vitrine_tests 0, two C4805 cassette comparisons to fix. Running vitrine_tests [x1] to check IPL replay and typed BASIC.

vitrine_tests [x1] exit 1. Shared formats and all three IPL save/replays passed. BASIC test entered TV Timer when T was pressed. Check ROM boot selection and FDC accesses.

Fixed C4805 and added temporary port hook to disk test. Rebuilding vitrine_tests then [x1basic] to trace commands around IPL 021A.

Build 0, [x1basic] 1. IPL reported File mode error after one sector. At 0254 it reads stale data before polling DRQ, while shared WD1793 asserts immediately. Added local two-MFM-byte search delay. Rebuild tests and retry.

- [x] Disk HuBASIC CZ-8FB01 on X1: ninja vitrine_tests 0, [x1basic] 0, controller PRINT 6*7 gives 42. Next check tags, tools, turbo and tape. Remove temporary hook.

vitrine_tests --list-tags 0, AY uses [psg], include [ppi] too. Implementing Z80 DMA with active-low FDC DRQ, then CTC and SIO. MAME X1 wires ZC0 to TRG3.

DMA .h/.cpp, README and FDC-to-RAM wrap test registered. Next connect DMA, CTC, SIO and add turbo boot checks.

Connected CTC, SIO, DMA and interrupt acknowledge. Added optional CZ-800C IPL edge-loop acceleration (0630,0638,0643), expanded disk test to both turbos and added tape test. Rebuild vitrine_tests and run [x1].

DMA integration build 0. Now running vitrine_tests [x1] including potentially long cassette boot and turbo disk checks.

vitrine_tests [x1] exit 1, 23/25. DMA and cassette BASIC typed 42 passed. Both turbo models reached HuBASIC but dropped P at frame 500. Change tests to wait for Ok. Next check CLI capture facilities and media.

Added temporary PNG capture and hidden 20-title survey to tests/x1_tests.cpp, scratch build/x1-check. Wait for Ok before typing. Running ninja vitrine_tests and [x1] again to verify and inspect pictures.

Build 0, [x1] 1 (22/25). First Ok precedes RUN Start up.Bas. Inspected 300-frame IPL captures (FD0 search) and tape BASIC showing 42. Increase IPL wait to 900 and disk wait to 650.

Rebuild vitrine_tests, then [x1boot],[x1basic] to verify final IPL menu and disk prompts. Next [x1survey] serial local title survey.

- [x] 3 and 4. Build 0, [x1boot],[x1basic] 0 (9 assertions). Inspected all three IPL menus at frame 900 and all three CZ-8FB01 screens with 42. Model 10 works here. Running [x1survey] serially to capture 20 games across four media.

[x1survey] 0 (capture harness only). Viewed 20 final and ten early PNGs. Clear Gradius, Shanghai, Dragon Slayer, Riglas, Cross Chase, Rally-X TAP, Space Hamburger TAP. Galaxian colours scrambled, Mappy and Xevious partial. HFE blank. Investigate raster and timing before more captures.

Added 1.2 s drive motor hold, PC6 width selection, centred CRT sync and optional CZ-8CB01 polling skips. Writing cassette SAVE/LOAD test, then build and run [x1record].

Build 0, [x1record] 1. SAVE reached Writing but no completed output at 700 frames. Check BASIC transport code and required duration.

CZ-8CB01 0D6D waits about 8.5 s before writing the leader. Increased SAVE wait to 1200 frames, added Super Barricade LOAD test. Rebuild and run [x1record],[x1load].

- [x] SAVE round trip. Build 0, [x1record],[x1load] 1. CSW SAVE, NEW, LOAD, RUN printed 42. Inspected Super Barricade LOAD and red Japanese title with WAIT A MIMUTE. Test incorrectly searched for English title, replace with actual output.

Corrected Super Barricade test to match its on-screen WAIT A MIMUTE. Preparing second 21-title [x1survey] run with longer waits, HFE and turbo Gandhara. Rebuilding vitrine_tests then running serially.

Second [x1survey] build 0, run 0. Inspecting frames 620 and 1140 and PC diagnostics now.

- [x] 5. Viewed Mappy, Xevious, Nocturne HFE, Trump-kyou, Portopia, Haja No Fuuin, Ancient Ys, Crimsin, Euphory, Gall Force, Super Laydock titles. Gandhara and XZR blank, Gall Force reports disk read error. Next retain regression checks, test acceleration and drive write-back.

Added ROM cartridge slot and address latch (IPL 015D), fixed stale drive report cache and improved firmware descriptions. Preparing synthetic controller and cassette equivalence tests.

Resumed. Rerunning [x1record] on the last built binary as requested before rebuilding with the ROM slot changes.

[x1record] exit 0, 3 assertions on the last binary. Next remove temporary captures and survey and add permanent regression tests.

Temporary survey removed. Added synthetic IPL bus and MB8877 write-back tests, two game tests and normal vs accelerated Space Hamburger RAM comparison. Running ninja-wt.cmd x1 vitrine_tests then [x1bus],[x1write],[x1games],[x1speed].

Build 0, [x1bus],[x1write],[x1games],[x1speed] exit 1, 15/16. ROM latch, extended writes, both disk exports, HFE and same-memory acceleration passed. Inspect Cross Chase VRAM spacing.

Cross Chase stores literal spaced lettering in the D88. Test corrected. Implementing a separate 416-line turbo scan at 60 Hz (24.96 kHz approximation) to render every 400-line raster.

Turbo CRT now draws all 400 lines with SCRN D0, split GRAM for D6 and stable fractional CPU clocks across switches. Next add synthetic turbo, PSG and tape format checks.

Added synthetic 400-line odd raster, joystick and 16 kHz tape tests. Rebuilding vitrine_tests and running [x1bus],[x1format],[x1games].

Build 0. [x1bus],[x1format],[x1games] 1, 13/14. Cross Chase lettering confirmed and joysticks pass. Test counted 32 blue pixels because PC6 defaults to 320 dots. Programme the PPI for 640 dots.

Turbo BMNO selects distinct 64 KiB pages with BMCS low. Added transport call in x1.cpp, now implementing sub_cpu.cpp transport and calendar before next build.

Clock now rolls date and weekday at midnight. Fast wind advances tape edges, APSS stops at adjacent blocks without wrapping. Rebuild and run [x1bus],[x1write],[x1format].

- [x] 6. Build 0 with one fill conversion warning. [x1bus],[x1write],[x1format] 0, 18 assertions in 5 tests including turbo odd rasters. Next fix warning, review style, docs and final verification.

Fixed warning, added CAPS/KANA lock state and shifted legends, annotated commands and stopped tape on reset. Next format owned files and start ordered verification.

clang-format -i on X1, DMA and D88 sources 0. Starting ordered verification with ninja-wt.cmd x1 vitrine_tests and vitrine_tests [x1] including full tape runs.

Final ninja-wt.cmd x1 vitrine_tests exit 0, no compiler warnings. Running [x1] now.

- [x] vitrine_tests [x1] exit 0, 57 assertions in 14 cases including tape BASIC, Super Barricade, recording, replay, media and turbo video. Running shared Z80/CRTC/PSG/PPI/WD1793 tests and CTC/SIO.

vitrine_tests "[z80],[crtc6845],[psg],[ppi],[ppi8255],[wd1793],[z80ctc],[z80sio]" exit 0, 3470 assertions in 89 cases. Running [mz],[msx],[einstein],[pcw] for peer regressions.

vitrine_tests [mz],[msx],[einstein],[pcw] exit 0, 18493 assertions in 56 cases. Running [allcores] for debugger and undisturbed-state comparison.

- [x] 7. vitrine_tests [allcores] exit 0, 2256 assertions. Running ninja-wt.cmd x1 vitrine_cli then requested 300-frame PNG dump and 600-frame WAV check.

ninja-wt.cmd x1 vitrine_cli 0. vitrine-cli run --core x1 --frames 300 --firmware-dir tests/data/local/firmware --dump build/x1-check/f.png 0, 300 frames with none duplicated or dropped. Next WAV for Gradius and inspect PNG.

Viewed f_000300.png, sharp white FD0 search text and black border. CLI run --core x1 --frames 600 with Gradius --dump build/x1-check/gradius.wav 0. Python wave check 0: stereo 48000 Hz, 480000 frames, exactly 10 s, range -4083..9647. Writing docs before CTest.

Created docs/x1.md, indexed both documents and clarified the MAME references. Next run the full CTest command with the task's explicit -j 4 and inspect failures.

CTest --test-dir build/win-msvc-debug -j 4 exit 0 in 3102.97 s, 1657 listed, 1656 passed, one ffmpeg odd-frame x264 test skipped. No failures. Next check diffs, close docs and delete build/x1-check.

git diff --check 0. Updated docs/README.md decision log and docs/x1.md CTest results. Scratch folder contains only this run's captures, WAVs and diagnostics. Removing build/x1-check only.

- [x] 8. Deleted and verified absence of build/x1-check (0). All eight phases checked. No pending builds or half-written files. Remaining accuracy and compatibility issues are in docs/x1.md, especially turbo timing, CAS, Galaxian, Gall Force, Gandhara and XZR. No commit or push.
