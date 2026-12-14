# Thomson second generation

1. [x] Read repo guidance, first generation and local references. Map firmware and models.
2. [x] Extend src/cores/thomson/{machine,thomson,keyboard,cassette,disk} and headers for banking and boot.
3. [x] Gate array video, screen inspection and tests.
4. [x] Keyboard protocols, layouts, BASIC, pointer and sound.
5. [x] Tape, cartridges, floppy controller and media tests.
6. [x] State, determinism and regressions.
7. [x] docs/thomson.md, index, launcher, THIRD-PARTY-NOTICES.md and licenses, final checks.

All seven new models boot and print 42. The final ordered checks passed with one unrelated CTest skip.
Open items include nonstandard disk formats, the 2 MiB cartridge mapper, mouse application checks,
keyboard photo comparison and pen calibration. See [thomson.md](thomson.md).

## Checkpoints

[x] 1. Read guidance, licensing, existing core, MC6846 and local MAME maps. Git sha1sum exit 0 to build/thomson.sha. Split files differ from current MAME ROM_START. Implement all seven models, shared TO8/MO6 page distortion, separate TO9 decoder. No builds yet.

Model declarations, launcher and firmware SHA table added. machine.h now uses vectors for larger memory. Pending machine.cpp allocation and bus edits before building.

machine.cpp now maps BIOS, software, cartridge RAM, data and system windows, and MO6 matrix. Gate I/O, rendering and state pending before first compile.

Gate registers, pen FIRQ, 16 MHz renderer (video.cpp), palette and state added. MAME bitmap4 is four colours at 320, bitmap16 is 160. Formatting then running ninja-wt.cmd thomson2 vitrine_tests and [thomson] to check integration.

Test build exit 0 (vswhere unavailable but Ninja works, byte fill warning at machine.cpp:77). Running vitrine_tests.exe [thomson] for first-generation regression.

[thomson] exit 0, all 12 cases / 323 assertions. Implementing keyboard links before CLI checks to allow ROM handshake. No new boot verified yet.

KeyLink .h/.cpp and to_kbd attribution registered. CP1 timing, ACIA keyboard and peripheral packets drafted. Bus and key caps pending, uncompiled.

Keyboard bus links, matrices, layouts and bindings wired, mouse axes feed ACIA. TO8 game port mouse still pending. Fixed byte fill warning. Formatting then ninja-wt.cmd thomson2 vitrine_cli and 300-frame dumps to inspect boots.

CLI build exit 0. Starting TO8 300-frame dump in build/thomson-check, then other models serially.

TO8 CLI 0, frame 300 cyan TO8 menu with 512K and BASIC 512. Next CLI TO8D 300 frames.

TO8D CLI 0, frame 300 shows TO8D logo, 512K and both BASICs. Next CLI TO9 300 frames.

TO9 CLI 0, 192K and BASIC 128. Both software titles say Fiches. ROM header inspection shows letters identify applications, need swap 0b/1a in thomson.cpp. Next CLI TO9+ 300 frames.

TO9+ CLI 0, inspected 512K menu. Next CLI MO6 300 frames.

MO6 CLI exit 0 but black frame 300. Tracing first two frames before checking other MO models.

MO6 trace exit 0. $F19F requires bank 1 on reset, PA5 floats high. Switched ROM select to out_sink, corrected TO9 resident ROM pairing. Rebuilding CLI for MO6 and TO9.

CLI rebuild 0. Next CLI MO6 300 frames.

MO6 CLI 0, 128K and BASIC 128 now visible. Next CLI MO5 NR 300 frames.

MO5 NR CLI 0, 128K Léanord Thomson screen. Next CLI PC 128 300 frames.

PC 128 CLI 0, blue and yellow Italian menu. Next CLI TO9 300 frames.

[x] 2. TO9 CLI 0, Fiches and Paragraphe confirmed. All seven menus inspected. Preparing Lua keyboard runs and WAV check, starting TO8.

TO8 Lua CLI 0, BASIC 512 printed 42 at frame 420 via KP1 KP6 1 KP7. Next CLI TO9+ 420 frames.

TO9+ Lua CLI 0, BASIC 512 printed 42 via ACIA. Next CLI MO6 420 frames.

MO6 CLI 0, BASIC 128 printed 42 with Shift+1. Next CLI TO9 600 frames.

TO9 CLI 0, KP3 left menu at frame 600. WAV 576000 stereo samples at 48000 Hz = 12 seconds. Fixed log encoding after wave script exited 1. Testing D instead.

TO9 D CLI 0, still menu. Sampling PC with Lua for 220 frames.

PC sample CLI 0, TO9 loops at $3435 waiting for live INIT. Corrected gate read and enabled TO9 mirrored WD ports, 80-track FD geometry. Rebuilding CLI for TO9 BASIC.

CLI build 0. Next CLI TO9 420 frames.

TO9 420 CLI 0, accepted KP3, still polling WD $E2C6. Trying 920 frames with 630-frame delay.

TO9 920 CLI 0, BASIC 128 ready by frame 450 and 42 visible. Adding [thomson2] cases for all seven via existing local test helpers plus a separate hardware test file.

New seven-model BASIC and replay test in thomson_tests.cpp. Formatting and running test build and [thomson2].

Test build exit 0. Running vitrine_tests.exe [thomson2] to verify the new models.

[x] BASIC and replay on all seven, [thomson2] exit 0, 14 assertions. Next THMFC1 and game port mouse, media trials, hardware tests. New modes still need game checks.

THMFC1 .h/.cpp drafted with rotational MFM read, CRC, motor, step, status and state, notices added. Writes unsupported as yet. Machine and CD 90-351 wiring next before compile.

Integrated and CD 90-351 THMFC1 bus, four CD ROMs, disk services, state and .rom extension wired. Formatting then CLI build for MultiDOS and game checks.

CLI build 0. Staged local media copies under scratch. Running TO8D MultiDOS (B).

MultiDOS CLI 0 but Device I/O Error. Running Lua port trace at $E7D0-D7 for controller timing.

Lua trace stalled after frame 211, stopped own CLI PID 28044 (exit 1) after path check. Trace showed A1 A1 FE, second ID sync mistaken for data. Skip ID remainder. Rebuilding CLI and retrying MultiDOS.

CLI build 0, checking MultiDOS. Next CLI TO8D 350 frames.

TO8D CLI 0 still Device I/O Error. Saving frame 149 then tracing instructions from there to examine ROM byte loop.

Frame save 0. --load-state unsupported (exit 1), using Lua savestate.load for four-frame trace.

Lua state trace 0. TO8D $E3E5 stops reading after 256 bytes, so CRC bytes must not trigger BYTE overrun. Corrected, relinking CLI and retrying MultiDOS.

CLI link 0. Next CLI TO8D 380 frames.

CLI 0, error persisted. Trace comparison with FD showed 66 good bytes then index gap. Track has 5978 bytes vs 6250 per turn, removed premature wrap. Rebuild CLI and try again.

CLI link 0. Next CLI TO8D 420 frames.

MultiDOS 420 CLI 0, no Device I/O Error, grey at frame 420. Extending boot. Next CLI TO8D 850 frames.

MultiDOS FD CLI 0, B boots Initiation au Basic 512. Trying option 2 for DOS. Next CLI TO8D 550 frames.

TO8D option 2 CLI 0, still dimmed menu at 550. Test 1000 Bornes with B. Next CLI TO9+ 650 frames.

TO9+ CLI 0, 1000 Bornes still loading at 650. Testing Grand Prix 500cc K7 via BASIC 1 RUN. Next CLI TO8 610 frames.

TO8 CLI 0, only RUN visible, loader may be accelerated. Delay command until frame 492. Next CLI TO8 840 frames.

TO8 Grand Prix CLI 0, Found INTRO BAS at 840. Inspecting shorter tapes and disk directories. Need full DOS and game screenshots.

Added Lua PC sampling. Trying 1000-frame option 2 MultiDOS and MO6 Bomber.

TO8D CLI 0, 3 1/2 Disk BASIC 1.1 OK on MultiDOS option 2 by 650. Trying Bomber through RUN with Shift+3. Next CLI MO6 900 frames.

MO6 Bomber CLI 0 Found BOMBER BAS at 900. Trying longer 1000 Bornes disk load on TO9+. Next CLI TO9+ 1300 frames.

TO9+ 1000 Bornes FD CLI 0, green title, road and credits at 1300. Repeating Bomber for gameplay. Next CLI MO6 1450 frames.

Bomber 1450 CLI 0 still Found. Added DCMO6 metadata handling, game_mouse quadrature, relative pointer axes and second-generation mute. Formatting then CLI build and longer Bomber run.

CLI build 0. Running 1700 frames of Bomber with block sampling to check progress.

MO6 Bomber 1700 CLI 0, loaded all 32 blocks and displayed French game instructions with plane. Next TO cartridge and game in enhanced modes.

Trying standard MAME list Blitz cartridge. TOSEC Goldorak is 2 MiB outside classic four-bank geometry. Next CLI TO8 180 frames.

TO8 CLI 0, Blitz shows as 0. Selecting it. Next CLI TO8 390 frames.

TO8 CLI 0, Blitz populating blue chessboard. Extending Grand Prix tape through INTRO. Next CLI TO8 1350 frames.

TO8 Grand Prix CLI 0, frame 1350 blue Microids Grand Prix loading title. Next find bitmap game and exercise SAP.

Checking double-sided 640K Goldorak FD with B. Next CLI TO8D 820 frames.

Goldorak CLI 0 still reading at 820. Test YRprod Tetris FD. Next CLI TO8D 1350 frames.

Tetris FD CLI 0, 80-column YRprod loading logo and progress bar inspected at 1350. Disassembling TO8D disk ROM for write protocol. Then device tests and final verification.

TO8D disassembly exit 0, $E190-1C7 sends two A1s, FB and 256 data bytes. Sector overlay declared and mounted in disk.cpp/thomson.cpp, THMFC1 implementation pending before build.

THMFC1 standard MFM sector write, read-after-write, overlay state and spin-down drafted. Next register independent bus, palette, mouse and disk tests.

Registered second_generation_tests.cpp. Formatting, building vitrine_tests and running [thomson2] to check memory aliases, CRT output, ACIA, THMFC1 and BASIC replay.

Test build 0, running [thomson2].

[x] [thomson2] 0, 574 assertions / 5 cases including hardware checks and all BASIC replays. Adding local MultiDOS, SAP and tape regressions. Review state and code before final ordered checks.

Added [thomson2media] MultiDOS, SAP and Bomber tests, keypad captions and punctuation bindings. Format and build tests then run media cases.

Media test build 0. Running vitrine_tests.exe [thomson2media] including mid-disk replay.

[thomson2media] 0, 266 assertions including SAP write/restore and Bomber, MultiDOS skipped due to MAX_PATH. Use extended Windows path. Rebuilding tests then running MultiDOS specifically.

Test rebuild 0. Running vitrine_tests.exe "TO8D loads*".

TO8D loads* 0, all three assertions passed. [x] media checks for tape, cartridge, FD and SAP. Next test all pixel decoders and tidy documentation before ordered verification.

CRT regression now samples all 13 display encodings. Fixed JANE override priority and unique dirty sector labels. Format, build tests and run palette case first.

[x] All-mode CRT check TO8 palette* 0 (37 assertions), test build 0. docs/thomson.md and index updated. Starting ordered final build, [thomson], [mc6846],[cd90], [m6809],[mc6821], [allcores], CLI and ctest.

git diff --check and ninja-wt.cmd thomson2 vitrine_tests exit 0. Starting full [thomson], including original tape and WD cases.

[thomson] exit 0, 20 cases and 1192 assertions. Running [mc6846],[cd90].

[mc6846],[cd90] exit 0, 7 cases / 315 assertions. Running [m6809],[mc6821].

[m6809],[mc6821] exit 0, 11 cases / 193 assertions. Running [allcores] to check host services.

[x] 6. [allcores] exit 0, 1786 assertions. Building vitrine_cli then default 300-frame TO7 dump and remaining BASIC screens.

vitrine_cli build 0. Running vitrine-cli run --core thomson --frames 300 --firmware-dir tests/data/local/firmware --dump build/thomson-check/f.png.

Default CLI 0, inspected cyan TO7 menu. Checking 42 on TO8D. Next CLI TO8D 420 frames.

TO8D CLI 0, 42 and OK. Next CLI MO5 NR 420 frames.

MO5 NR 420 CLI exit 0, BASIC 128 shows 42 and OK. Resuming with PC 128 at 420 frames, then Goldorak double-sided FD on TO8D.

PC 128 CLI 0, SIMIV BASIC 128 printed 42. All new BASIC pictures inspected. Running TO8D Goldorak 640 KiB FD through frame 3100 with state capture for continued loading.

TO8D Goldorak 3100 CLI exit 0, inspected full-colour artwork at 2200 and 3100. Add explicit THMFC1 side 1 test because the image alone cannot establish which head read the opening picture.

Added explicit head 1 FD write/read/restore case. MAME review found model-specific pen delays and TO8 fourth strobe. Adjusted machine.cpp, building tests then targeted THMFC1 and CLI pen selection.

Test build and vitrine_tests.exe "THMFC1 writes the second*" exit 0, 527 assertions. Rebuilding CLI then using Pen X/Y at the BASIC 512 menu square.

CLI build 0. Starting TO8 pen at (60,152) on frames 150-169.

TO8 pen CLI exit 0, frame 350 BASIC 512 OK. Repeating on MO6 with cd90_351 and a mounted SAP to verify extension ROM detection.

MO6 CLI 0, pen entered BASIC 128 with CD 90-351 and SAP. Need DIR to demonstrate actual disk access. Trying MO6 and TO9 DIR on 1000 Bornes FD.

MO6 FD CLI 0 still in BASIC initialisation at 530, likely AUTO.BAT. Switching DIR test to MGT SAP for both controllers.

MO6 SAP CLI 0, BASIC 128 OK but DIR typed before prompt. Delaying command to frame 446.

MO6 SAP CLI 0, CD 90-351 DIR lists PRAIG7 and AYCSAP, Double density 0: DSKF = 84. Running TO9 WD DIR.

TO9 SAP DIR CLI 0, 0: DSKF = 84 matches MO6. Running TO9 BASIC 1 with MultiDOS FD to verify WD boot.

TO9 MultiDOS CLI 0, menu remained after KP4 at frame 150. Retry at 230 with PC sampling to distinguish loading from returning to menu.

TO9 900 CLI 0. Samples at $3446 in the pen scan delay every 50 frames. Check with no disk and KP3 following latest pen timing change.

TO9 no media CLI 0, KP3 starts BASIC. Compare KP4 pulse without a forced release while idle.

TO9 KP4 at 130 CLI 0, WD code $E2E2 then $E0E5. Running through 1060 for the picture.

TO9 1060 CLI 0, loading. Disassembly 0, $E2E0 measures spindle speed, $E0E5 runs a 12288-iteration delay. Extending through 2250 frames.

TO9 2250 CLI 0. MultiDOS FD via KP4 at 130 reached 3 1/2 Disk BASIC 1.1 OK. Updating docs and repeating final ordered checks for pen and head 1 changes.

Hardware and media documentation updated, including verified TO9 boot and Goldorak artwork. Starting final ninja-wt.cmd thomson2 vitrine_tests and serial groups after pen change.

Final test build exit 0. Starting [thomson] including all local media cases and head 1.

Final [thomson] exit 0, all 21 cases / 1719 assertions, no skips. Running [mc6846],[cd90].

Final [mc6846],[cd90] exit 0, 7 cases / 315 assertions. Running [m6809],[mc6821].

Final [m6809],[mc6821] exit 0, 11 cases / 193 assertions. Running [allcores].

Final [allcores] exit 0, 1786 assertions. Running ninja-wt.cmd thomson2 vitrine_cli for the final default dump.

Final vitrine_cli build exit 0. Running vitrine-cli run --core thomson --frames 300 --firmware-dir tests/data/local/firmware --dump build/thomson-check/f.png.

Final default CLI exit 0, TO7 cyan pen menu, 300 frames, none dropped. Starting C:\Program Files\CMake\bin\ctest.exe --test-dir build/win-msvc-debug -j 4 per task for full regression. Cleanup and final log pending.

CTest --test-dir build/win-msvc-debug -j 4 exit 0, 1492 total, 1491 passed, 1 skipped (FFmpeg odd-size x264, #1428), 1846.26 s. Cleaning only build/thomson-check, build/thomson-edit.py and build/thomson.sha.

Scratch cleanup complete. Recursive removal was blocked, so removed only the verified regular files and then the empty directory, exit 0. No local media or ROMs changed.
