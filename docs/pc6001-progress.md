<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PC-6001 progress

1. [x] Read local references, inventory firmware, trace boot and sub-CPU wiring.
2. [x] Base core, Z80, VDG, registration and boot tests in src/cores/pc6001, src/cores/{registry.cpp,CMakeLists.txt}, tests/CMakeLists.txt.
3. [x] 8049, keyboard, joysticks, audio, debug and replay. Check src/devices/cpu/mcs48 and src/frontend/{app,ui}.cpp and ui/theme.rcss.
4. [x] Tape formats in src/devices/storage/tape/formats, deck, SAVE round trip and cartridges.
5. [x] Trek, mkII, src/devices/sound/upd7752, SR video, OPN and disks. Consider 6601 variants.
6. [x] docs/{pc6001,README}.md, THIRD-PARTY-NOTICES.md and licenses, regression tests, pictures and WAV.

Started with no previous log. Read CLAUDE.md, shared brief and style guide. Use only the supplied Ninja wrapper and sequential commands. No build yet.
sha1sum tests/data/local/firmware/pc6001/* exited 0. All hashes appear in MAME ROM blocks, TOSEC Firmware supplied no new hashes. Critical issue: upd8049.ic17 BAD_DUMP, 1238/2048 bytes equal address low byte, even the reset JMP operand is damaged. mkII and SR NO_DUMP. Use intact 6601SR d8049hc-016.bin for compatibility, investigate P1/P2 and MOVX. MAME comments suggest 7.9872 MHz, 1 wait below 8000 and at A0-AF. Read licensing, style, MAME TODO, checked PC88 service layout and Dragon video. No builds yet.
6601SR ROM 0055 selects P1/P2 rows via table 007D then INS A,BUS. 04A4 makes a scan code, 052A translates via MOVP3 and 0782 encodes R7:R6 for serial transmission. This is a keyboard transmitter, not a full sub-CPU replacement. Plan to receive at encoder entry and model missing receiver/8255 and tape separately. Starting base implementation.
First draft wired and registered for PC-6001 and Trek, including Z80 hooks, keyboard transmitter, mode 2 PPI, AY, scanline video, cartridge slot and replay test. Added UI and MAME notices. About to run ninja-wt.cmd pc6001 vitrine_tests and [pc6001]. No tape or later models yet.
- [x] Base core compiles. ninja-wt.cmd pc6001 vitrine_tests 0 (wrapper prints vswhere warning), [pc6001] exit 1 on both 42 checks, screen reader at C200 blank. --list-tags 0, no ay3891x tag. Running shared tests, allcores, CLI build and dump to locate screen and inspect Z80.
Shared tag run 0 (21 cases 159 assertions, AY unmatched), allcores 0 (2538 assertions), CLI build and list-cores 0. First dump exit 1 missing directory, created build/p6shots then 300-frame run 0. Viewed green blank. CLI disassemble 0 for 0000 and 0E10, trace run 0: N60 0E3F sets mode 2, 0E78 and 0E8F poll PC3 then PC5/7. Stuck 106D waiting for FECA. Implemented command 06 delayed cursor report IRQ 16h per MAME. Rebuilding tests and rerunning [pc6001].
Build 0, [pc6001] 1. Both now boot and type "print  6 *7" giving 6 and syntax error. ROM 00C4 transmits type 2 for cursor state changes (SPACE and SHIFT), not text. Filter these and rerun build and tests.
- [x] Phase 2 base and Trek prompt. ninja-wt.cmd pc6001 vitrine_tests 0 and [pc6001] 0, 4 assertions. Both answer 42 and replay. Next CLI rebuild, visual checks with Lua, audio and cart, then tape. Keyboard needs extra keys and lamps, separate 8049 debug disassembly still open.
CLI rebuild 0. Lua 811 frames 0, viewed 120 startup, 320 BASIC 42 and 811 SCREEN 3 FC error on default page count. Canyon Climber slot 0 ZIP CLI 600 frames 0, viewed ladders and score, WAV 480618 stereo frames/48000 = 10.012875 s, nonzero (MAME raw refresh ~59.92 Hz). TOSEC has 83 CAS, 21 P6, no P6T. Trying Trek with 2 pages and SCREEN 1,3,3.
Trek CLI 861 frames 0, saw prompt and 42, SCREEN 1,3,3 failed (only 2 pages). TOSEC Astero contains token 9F followed by 3,2,2. Rerunning as a BASIC program ending in GOTO to keep graphics visible.
CLI Lua 908 frames exit 0, observed yellow diagonal on green from SCREEN 3,2,2 / PSET / LINE. Disassemble 1A98-1B50 exit 0: 1AE1 sends 38 then byte via 0E8F, 1B14 sends baud then mode. Plan PC-88 CAS pulse encoder for P6/CAS, own receiver and serialiser on tape deck, defer OBF acknowledge until shift complete. Slot 1 tape.
Tape draft integrated slot 1, deck CSW/WAV, PC-88 CAS encoding with short leader option, unverified P6T footer assumption, PC-6001 modem and state. About to build vitrine_tests and run [pc6001] including new CSAVE to fresh CLOAD test.
Build 0, [pc6001] 1 (11/12 assertions). CSAVE and CLOAD both stuck. Disassemble 1A50 0: PLAY before motor, CSAVE polls bits 3 and 7 of write-only 93 at 1AF3 so return open bus. Fixed both, rebuilding and rerunning record test.
- [x] Base CSAVE round trip. Build 0, [pc6001record] 0 (4 assertions). Next rebuild CLI and load TOSEC Astero, then mkII.
- [x] Base real tape. CLI build 0, TOSEC Astero CAS slot 1 via Lua CLOAD/RUN 4045 frames exit 0. Viewed 3600 Found:astero Ok and 4045 THE ASTERODIAN with ships and score. Next mkII BIOS banks F0-F2, video C0-C2 and speech E0-E3 per MAME.
mkII draft adds model, ROM banking, 40x20 and bitmap scanlines, µPD7752 register protocol only. Building vitrine_tests, running [pc6001], rebuilding CLI and inspecting mkII startup.
Tests build 0 and [pc6001] 0 (4 cases,16 assertions; mkII not yet in BASIC test), CLI build 0 and mkII 300 frames 0. Confirmed five-option BASIC menu; testing 5 with Lua.
- [x] mkII 5, RETURN, RETURN and PRINT 6*7 via Lua exit 0, viewed N60m-BASIC 42 at frame 438. Need regression test. SR plan: 8 KB separate banks 60-6F, native 3.579545 MHz, VRTC vector BC, C8/C9 modes and YM2203 at 4 MHz. MAME SR maps internal FDC rather than PC-80S31K, investigate separately.
SR draft native ROM banks, graphics aperture, text, VRTC and YM2203. 640-wide output currently doubles 320 bitmap pixels. Next tests build, [pc6001], CLI build, SR startup dump.
SR tests build and [pc6001] 0 (16 assertions), CLI wrapper exit 1 LNK1235 corrupt COFF symbol table in vitrine_pc6001.lib. Sorted includes to trigger recreation of the library and retrying.
CLI retry 0. SR dump 300 frames 0, viewed PC-6001MK2SR WORLD menu. Trying option 6, PRINT and WIDTH 80,25.
- [x] SR Lua 786 frames 0, viewed N66SR 42 in both 40 and 80 column WIDTH 80,25. Correction: MAME pc6601_fdc_io does include an external PC80S31 interface via B1 bit 2 at D0-D3. SR ROM1 4356..43C3 and ROM2 76CB..77E0 contain D0-D3 IN/OUT. No disks anywhere under tests/data/local/pc6001 (all 10 ZIPs are cartridges). Plan PC80S31K slots and synthetic D88 check.
sha1sum pc80s31k_* 0. Integrated optional K unit, slots 2/3 with state and write-back, and extended 42/replay to all four models. About to build vitrine_tests and run [pc6001].
Build 0, [pc6001] 1: SR including replay passed, mkII test saw empty page 8400 with function row. Added page diagnostics and menu RETURN, edit row (8049 05E0), lock lamps and tests. Rebuilding and running [pc6001basic].
Build 0, [pc6001basic] 1, mkII diagnostics show 42 at C400, other three passed including lamps. Fixed screen reader, added kana table, corrected SR timer divider and keyboard crystal. About to rebuild and run [pc6001] with CSAVE on all models.
- [x] PRINT, lamp count, state replay and CSAVE/Stop/CSW/CLOAD/RUN on all four models. Build 0, [pc6001] 0 (36 assertions/4 cases). Next synthetic D88, controller debug, TOSEC regression, docs and final verification.
Added MCS-48 disassembler at 10000-107FF and RAM/register inspection. Generated scratch D88 of 80 tracks x 16 sectors of HALT bytes. Rebuilding vitrine_tests, running shared tags, rebuilding CLI, trying SR disk and sub-CPU disassembly.
Build 0, shared 0 (22 cases/163 assertions), CLI build 0, disassemble 10000-10015 0 confirms JMP 009h. Synthetic D88 SR startup 0 at menu. ROM2 702D selects internal via F3 then 705A selects external via F7. Checking option 6 with disk.
SR with synthetic disk and option 6 exit 0, viewed disk BASIC How many files? prompt. Testing DSKI$ and DSKO$ through Lua.
CLI disk run 1387 frames 0. DSKI$(1,0,1) displayed repeated v (76h). DSKO$ with a fourth parameter returned syntax error. ROM1 5A56 expects three arguments and writes the buffer. Added synthetic sector transfer test. Building vitrine_tests and running [pc6001disk].
- [x] D88 sector read and write-back: vitrine_tests build 0 and [pc6001disk] 0, 4 assertions. SR system1 DACC loads sector at C000, DB23 checks PL and DB29 checks I then CALL C003. Testing a synthetic IPL game using the joystick and SR text mode.
- [x] Disk boot. Synthetic D88 with IPL and original Star Catch program, SR option 6 CLI 1387 frames 0. Viewed frames 401 and 1387, title, score, catcher and star moving. No commercial disk images supplied. Next fixed CRT profile, IPL regression and firmware metadata cleanup.
Integrated CrtMonitor with 912-dot NTSC profile, optional damaged IC17 execution for debugging, IPL test. Building vitrine_tests then running [pc6001basic] and [pc6001disk], rebuilding CLI and viewing CRT.
Build 0, [pc6001basic],[pc6001disk] 0 (17 assertions) CLI build 0 startup 300 frames 0. Viewed 640x480 N60 with border. Next model video bus holds per MAME video_sync_cb and add real TOSEC/ROM checks.
BUSREQ draft and TOSEC Ascend P6, Tutankham cartridge tests in place. Building vitrine_tests and running [pc6001media],[pc6001basic].
Build 0, [pc6001media],[pc6001basic] 0 (15 assertions) including TOSEC loader listing and cartridge VRAM. Running [pc6001record] after contention changes.
[pc6001record] exit 1 (15/16), mkII still saving after 500 frames. Test now waits for tape motor stop with timeout then presses Stop before export. Building and running mkII section.
Build 0, [pc6001record] -c pc6001mk2 0 (5 assertions). No independent beeper I/O in MAME or named BEEP token in N60. Added PRINT CHR$(7) test to measure writes to A1 and nonzero samples. Building and testing [pc6001sound].
Resumed 2026-12-19. Last vitrine_tests build 0, [pc6001sound] 0 (3 assertions), bell confirmed via A1 PSG writes. The Ascend loader test was expanded to all four models. Rebuild vitrine_tests then run [pc6001media].
Build 0, [pc6001media] 1 (8/9). SR CLOAD found LOADER, expected PEEK missing after LIST. Added post-LIST screen diagnostics and extra display time. Rebuilding and rerunning SR section.
Build 0, [pc6001media] -c pc6001mk2sr 1. After LIST the data is there, but N66SR decodes N60 PEEK as NOT. Use the real mode 1 menu choice on mkII and SR for this N60 loader. Rebuilding tests and rerunning [pc6001media].

Build 0 and [pc6001media] 0 (2 cases, 9 assertions). All models load and list the Ascend P6 in mode 1. Drafting core doc, index, decisions and limitations.
CLI disassemble SR 0AC0,09AF,1150,11F6,141B all 0. 0ACA translates mode 2 to C1 bits 3:2=00. 116D halves X then clears low two bits and selects byte 1 for the left 4 pixels, 0 for right. 11F6 masks 8,4,2,1. Second plane +2. 141B reverses four CLUT slots. Implementing SR 640 x 200 and checking distinct adjacent pixels.
C1 high resolution rendering added. Synthetic IPL writes 80 four-byte groups of alternating pixels. Rebuild and run SR IPL case.
- [x] 640x200 SR. Build 0, vitrine_tests "SR executes the IPL*" 0 (643 assertions, all 640 pixels checked). Writing docs and preparing full checks.
- [x] docs/pc6001.md, index and decision 43, notices, firmware labels and gamepad bindings. clang-format and LF inventory 0. Final sequential verification begins: ninja-wt.cmd pc6001 vitrine_tests then vitrine_tests.exe "[pc6001]".
Final test build 0. [pc6001] exit 0, 699 assertions in 9 cases. Running shared tags and [allcores] next.
Shared filters [z80],[mcs48],[mc6847],[ay3891x],[ymopn],[pc80s31] 0 (163 assertions in 22 cases, AY tag unmatched); [allcores] 0 (2538 assertions). Next CLI build, list-cores, startup captures of four models, Canyon Climber WAV and images, cleanup then CTest.
CLI build, list-cores and four run --sync model=... --frames 300 startup captures all exited 0. Viewed original and Trek page prompts and mkII and SR menus. Running final 600-frame Canyon Climber capture.
Canyon Climber CLI 600 frames 0, frame 600 shows PRESS BUTTON TO BEGIN, 480618 stereo 48 kHz frames (10.012875 s), non-silent. Recursive cleanup was blocked, verified directory and removed only generated files then empty directory (0). Starting full CTest with & 'C:\Program Files\CMake\bin\ctest.exe' --test-dir build/win-msvc-debug -j 4. No concurrent commands.

## Final verification, 2026-12-19

- [x] CTest --test-dir build/win-msvc-debug -j 4 returned 0 in 4346.13 s. 1773 passed, zero failures, one skipped (1709 FFmpeg odd-sized x264).
- [x] Final core, shared, allcores and CLI checks are recorded above. No dump directory retained.
- [ ] Remaining hardware work includes an intact original sub-CPU dump, receiver and serial wiring, speech synthesis, measured IRQ and bus timings, multi-block P6T, exhaustive key and graphics coverage, and PC-6601 variants. See pc6001.md. The checked phases above cover the implemented scope only.
