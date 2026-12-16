<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PC-88 work log

1. [x] Read project rules, X1 and device interfaces, check local references and firmware.
2. [x] Implement and test uPD3301, uPD1990A and ymfm integration.
3. [x] Bring up PC-8001 text, keyboard and BASIC.
4. [x] Bring up PC-8801 and SR banking, graphics, interrupts and sound.
5. [x] Connect PC-80S31 and verify two-drive D88 boot and writes.
6. [x] Connect T88 and raw tapes and verify recording.
7. [x] Bring up MH and check remaining models.
8. [x] Verify controls, states, debug services, frontend, dumps and full suite.

Expected files include src/cores/pc88, src/devices/{video/upd3301,io/upd1990a,io/i8257,sound/ymopn,storage/drives/pc80s31,storage/floppy/controllers/upd765,storage/tape/formats}, external/ymfm, associated CMake lists and tests, core registry, frontend/app.cpp and launcher, licenses, THIRD-PARTY-NOTICES.md and docs/{README,pc88}.md.

Initial checkpoint. No code changed or checks run. Next read the rules and inspect the workspace.

Read rules and X1, reviewed service and device contracts. Git sha1sum on all local dumps passed (0), font is shared. Separate NEC controller for trailing position/attribute pairs, reuse 8257 channel 2. Created factory header and docs index. Next implement row DMA, serial clock and test both. Use the requested Ninja wrapper (internally -j 4), CTest capped at 3 per common brief.

[x] Added src/devices/video/upd3301/ implementation, README, tests and CMake entries. Compilation pending.

[x] Added src/devices/io/upd1990a/ implementation, README, tests and CMake entries. Compilation pending.

Starting ninja-wt.cmd pc88 vitrine_tests to compile both chips and check CMake integration. Then list tags and run [pc88].

[x] Ninja vitrine_tests, --list-tags and vitrine_tests.exe "[pc88]" all 0, 13 assertions in 2 cases. Switching to BASIC bring-up before FM to check the higher priority ROM paths first.

[x] keyboard.h/.cpp added, NEC matrix and lock states with X1 layout helpers. Unbuilt until factory integration. Next ROM declarations and machine.

[x] firmware.cpp/.h and docs table generated from verified local hashes and ROM_START sets. MA setup ROM needs investigation, left out for now. Next display and main CPU.

[x] video.cpp/.h added for 896x260 and 848x448 rasters, 60 Hz target per brief, CRT border, digital and analogue palette, text and planes. Unbuilt. Next machine bus and frame scheduler.

[x] pc88.cpp machine and factory drafted, debug services adapted from X1. No disk, serial or FM connection yet. Next register and build with prompt tests.

Starting ninja-wt.cmd pc88 vitrine_tests for first integrated build, then [pc88basic] to locate ROM prompts and confirm the screen base. Registered eight models, keyboard theme and RGB bezel.

Integrated vitrine_tests build 0. Running [pc88basic] first with -x for one failing diagnostic.

[x] SR and original PC-8801 typed arithmetic and replay passed. [pc88basic] -x missing argument 1, -x 1 failed 1 on PC-8001 whose RAM shows 4 2 at double pitch. Fixed test pitch. Rebuilding and running [pc88] across eight models.

[x] vitrine_tests rebuild and [pc88] 0, 29 assertions in 3 cases. All eight models answered 42 and replayed by digest. Next run shared groups, [allcores], build CLI and inspect default monitor output before media work.

Shared [z80],[i8257],[i8275],[upd765],[ppi8255] 0 (52 cases), [allcores] 0 (2350 assertions). Building vitrine_cli then list-cores and SR 300 frame dump for visual check.

CLI build, list-cores and SR --frames 300 --dump build/pc88-dump/f.png all 0. Visually confirmed How many files(0-15)? and function strip in frame 300. Next PC-80S31, then tape and FM.

[x] Added src/devices/storage/drives/pc80s31/ implementation, README, tests and CMake entries. Compilation pending.

Connected the drive, D88 export and tape bay in pc88.cpp. Auto-boot with drive 0 occupied, otherwise skip disk search. Starting ninja-wt.cmd pc88 vitrine_tests and [pc80s31], followed by CLI build and Dig Dug SR dump.

[x] Drive integration vitrine_tests and [pc80s31] both 0, crossed data and handshake passed. Building CLI and dumping 600 frames to check real disk boot.

CLI build 0. --media drive_0= rejected (PowerShell 1), numeric --media 1= Dig Dug SR 600 frames 0, returned to BASIC. Adding temporary disk I/O diagnostics, rebuild CLI and trace startup.

Trace CLI build and 150 frame run 0. Disk ROM read stale ready change C0 after recalibrate, before seek completed. Added opt-out ready_change_irq to upd765 (default unchanged), rebuilding CLI and rerunning numeric slot trace.

CLI rebuild 0. Trace redirection PowerShell 1 despite 150 completed frames. ST0 now 20, disk ROM seeks to track 10 and back. Removed temporary diagnostics, rebuilding CLI and dumping 600 frames again.

CLI and Dig Dug 600 frames both 0, function strip only at 420. Inspecting --state-text at frame 360 to locate disk wait.

Dig Dug --state-text 360 returned 0, sub-CPU at 02B4 and main at 37EA. Need longer run or second title. Added ymfm OPN sources and licence byte-for-byte, CMake and notices. Next clock wrapper, timer test and replay.

[x] Added src/devices/sound/ymopn/ implementation, README, tests and CMake entries. Compilation pending.

Starting tests build with dedicated wrapper target to isolate third-party headers. Check [ymopn] before integration.

[x] vitrine_tests and [ymopn] both 0, 8 assertions in 1 case. Wired SSG inputs and OPN/OPNA into core with timer events and raster batches. Next build and [pc88] replay, CLI and Tetris D88 capture.

[x] FM-enabled build and [pc88] 0 (39 assertions, 5 cases). Replay still matches all eight. Building CLI and capturing Tetris 600 frames to test disk and audio.

CLI and 600-frame Tetris capture 0. WAV 480000 stereo frames at 48 kHz, silent, function strip only. State showed repeated Sense Drive Status, ST3=30. MAME pc80s31k notes 07DD waits for TS. Added PC-80S31 wiring for TS rather than patching firmware. Rebuilding CLI and repeating Tetris.

CLI and Tetris dump 0, unchanged at 600. --state-text ignored alongside --dump (old timestamp). Rechecking state only at 360.

Dig Dug --state-text 0. ST3 fixed, first READ DATA failed ST1=10 overrun. ROM 02FE waits in EI/HALT per byte, so wire non-DMA RQM+EXM to INT alongside result interrupts. Rebuild CLI and inspect 360 state then capture.

Build and 360-frame state 0. Now 4096 bytes moved instead of zero but TC missing and disk waiting at 029C. Adding temporary BC/TC trace, rebuild CLI and run 210 frames.

CLI trace 0, BC unexpectedly C2C3, logging first data reads instead of only sector boundaries, rebuilding and rerunning 210 frames.

Trace build 1 C2361, scoped diagnostic counter in switch case. Retry CLI and trace.

Build and 210-frame trace 0. Disk CPU read data through 02A3 result loop. Shared Z80 INTERRUPT_0 uses RD_INC, skipping the IN after HALT for NOP vector 00. Compensate in drive FetchDB, diagnostics removed. Rebuild CLI and repeat 600-frame Tetris.

[x] CLI rebuild and Tetris 600 dump 0, inspected blue BPS logo. Extending to 1500 frames to check title and sound.

[x] Tetris 1500-frame dump 0. Inspected BPS PRESENTS TETRIS title and cathedral, partially drawn red and blue. Next inspect tape formats and disk BASIC media.

[x] Added src/devices/storage/tape/formats/pc88_tape/ implementation, README, tests and CMake entries. Compilation pending.

Added cassette.h/.cpp, deck motor, async USART, mark/space encoding, recording and raw/structured formats. Starting vitrine_tests and [pc88tape], then CLI with scripted BASIC and tape tests.

Build 1 missing <array> in format test, added it. Rebuilding vitrine_tests and running [pc88tape].

[x] vitrine_tests rebuild 0, [pc88tape] 0 (4 assertions). CLI build next. Prepared Lua scripts in dump folder to capture 42 and LINE/PSET, then inspect cassette load and save.

[x] SR CLI build and 800-frame graphics dump 0. Frame 800 visibly shows N88-BASIC Version 2.0, 42, red line and yellow point. Next capture other models.

Starting pc8001 350-frame CLI BASIC dump for boot and arithmetic.

pc8001 CLI capture completed. Check pictures in session for results.

Starting pc8801 350-frame CLI BASIC dump for boot and arithmetic.

pc8801 CLI capture completed. Check pictures in session for results.

Starting pc8801mh 350-frame CLI BASIC dump for boot and arithmetic.

pc8801mh CLI capture completed. Check pictures in session for results.

[x] PC-8001, PC-8801, MH captures 0 each, visually confirmed 42 and versions 1.1, 1.0, 2.3. Next tape SAVE readback and disk BASIC probe.

Running 600-frame PC-8801FR N88 BASIC v2.3 D88 on SR to inspect disk prompt and plan a write test.

Disk BASIC dump 0. Saw Disk version [May 24,1985] and file count prompt. Added local tape and drive 2 export tests. Starting tests build then [pc88record] -x 1 and [pc88save] for ROM feedback.

Build 0. [pc88record] -x 1 exit 1, PC-8001 CSAVE returned Ok and exported CSW but CLOAD waited. Checking disk round trip next before tracing USART.

[x] [pc88save] 0 (2 assertions). Two drives, FR disk BASIC saved to drive 2 then fresh SR loaded export and ran program. Added temporary cassette diagnostics, rebuilding and running [pc88record] -x 1.

Trace build 0. PC-8001 received 7A instead of D3. CSAVE uses port 30=0E then 0A during data. Inverted idle carrier to hold mark between UART frames. Rebuilding and repeating recording test.

[x] Build 0 and [pc88record] -x 1 passed 10 assertions on PC-8001 CSAVE and SR SAVE "CAS:X". Removed diagnostics. Rebuilding CLI and checking Mazy CMT via MON, L. Use client.screenshot for long tape runs.

CLI 0 and mkII 550-frame Mazy probe 0, MON L produced disassembly. Trying R for tape read.

mkII R 550 frames 0, monitor showed ?. Trying PC-8001 Mazy MON L at 600 baud instead.

PC-8001 Mazy 550 0, MON L waiting for tape. Running 6900 frames for full 600 baud CMT load and GC100 title via Lua screenshots.

[x] PC-8001 Mazy 6900 frames, 0. Inspected colour title after MON, L, GC100. Next PC-8801 T88 check.

Starting CLI SR 1050-frame LOAD "CAS:" and LIST on 3156 Coro Coro T88. First record is 380 bytes of tokenised BASIC at 1200 baud.

[x] SR T88 1050 frames 0. Inspected Found:BASIC and LIST of Square 3156 Coro Coro. MR disk BASIC header confirms media type 20, first face FM. Next support 2HD in PC-80S31K adapter without changing shared D88 defaults.

PC-80S31K now accepts 2HD D88 and converts FM boot face through shared decoders. F4 controls spindle and read rate. Starting vitrine_cli build and MH 2HD disk BASIC dump to check BIOS behaviour.

CLI link 1 LNK1235 on large vitrine_devices.lib. Separated drive into its own library to reduce COFF symbol count, retrying CLI and MH capture.

[x] Resumed. ninja-wt.cmd pc88 vitrine_cli exit 0 with separate drive target. Starting 600-frame MH run with 2HD MR N88 BASIC, checking picture and WAV.

[x] MH 600-frame 2HD run 0. Visually confirmed Disk version [July 22,1985] and file prompt at frame 600. Next review remaining models, tests and sound.

600-frame MH WAV verified 480000 stereo frames at 48000 Hz. MA combined setup SHA-1 absent even from TOSEC, booting directly with identical FA BASIC chips and MA dictionary. Added PC-8001mkII banking and packed graphics. Starting tests build and filtered BASIC cases.

[x] vitrine_tests build 0. [pc88basic] -c pc8001mk2 -c pc8801ma 0 (2 assertions, first filter only), -c pc8801ma 0 separately. Next test rendered graphics, kana lamp, OPNA rhythm and real tape and disk media.

Preparing CLI check.lua on remaining model prompts, N-BASIC switch and high monitor. Building vitrine_cli and running 380 frames per configuration. MAME opn_porta_r/B split one joystick across direction and fire registers. Correct the X1 wiring after checks.

pc8001mk2 check.lua 380 frames completed, frames 150 and after PRINT inspected.

pc8801mk2 check.lua 380 frames completed, frames 150 and after PRINT inspected.

pc8801mk2fr check.lua 380 frames completed, frames 150 and after PRINT inspected.

pc8801mk2mr check.lua 380 frames completed, frames 150 and after PRINT inspected.

pc8801fa check.lua 380 frames completed, frames 150 and after PRINT inspected.

pc8801ma check.lua 380 frames completed, frames 150 and after PRINT inspected.

pc8801 --sync nbasic=true check.lua 380 frames completed, frames 150 and after PRINT inspected.

pc8801mk2sr --sync high=true --sync columns40=true --sync rows20=true check.lua 380 frames completed, frames 150 and after PRINT inspected.

[x] CLI build and all eight additional picture runs exit 0. Saw 42 on six extra models, PC-8801 N-BASIC 1.2, SR high 40x20. Corrected SSG joystick pins and N-BASIC raw baud. Next add direct port, audio and media regression tests.

Added PC-88 port and audio replay probes, plus MH 2HD boot regression. Building vitrine_tests and running [pc88ports],[pc88hd] to verify the new coverage.

vitrine_tests build exit 0. Checking new sound and 2HD tests now.

[x] [pc88ports],[pc88hd] 0, 11 assertions including bit-identical replay of beeper and OPNA rhythm. Next check TOSEC games, OPN writes and cassette loading.

Added local [pc88load] (CMT payload and T88 listing) and [pc88game] (disk replay and YM2203 key-ons). Rebuilding tests and running both to check timing against the TOSEC files.

vitrine_tests build 0. Running the TOSEC regressions now.

[x] [pc88load],[pc88game] 0, 260 assertions. Mazy bytes match, Coro Coro loader lists, Tetris replay digest matches and game keys FM notes with audible output. Next inspect the full title and finish docs.

Updated MAME paths and drive README. Rebuilding CLI and running Tetris 2500 frames to inspect the title after the cathedral animation.

vitrine_cli build 0. Starting Tetris title.lua capture now.

[x] Tetris 2500 frames exit 0, frame 2400 shows the full BPS PRESENTS TETRIS title, coloured cathedral and sound credits. Next verify per-model cassette loads.

Added [pc88serial], a small tokenised PRINT program in both raw and T88 framing, loaded by the ten ROMs. Building and running first with -x 1 to check the records.

vitrine_tests build 0. Starting [pc88serial] -x 1.

[pc88serial] -x 1 exit 1, ROM skipped upper-case X with a lower-case filename. Switching to unnamed LOAD as on the Coro Coro tape. Rebuild and retry.

Build 0, rerunning [pc88serial] -x 1.

[pc88serial] 1, SR and original PC-8801 passed both. PC-8001 CLOAD requires a name. Retrying PC-8001 models first with lowercase x and an explicit filename after rebuild.

Rebuilt. Starting [pc88serial] -x 1.

[x] Build 0, [pc88serial] -x 1 exit 0. All ten ROMs loaded raw CMT and tagged T88 and ran the arithmetic program (20 assertions). Next finish docs and run final suite.

Named interrupt, timer, speaker and graphics control bits and ordered headers. Added [pc88video] to check 400-line plane split and analogue palette on the CRT. Rebuilding tests for the final sequence.

[x] vitrine_tests and [pc88video] 0, all five CRT assertions passed. Next write model and interface reference, then run the complete regression sequence.

Completed docs/pc88.md including model and port tables and SHA-1 list from firmware.cpp. Added decision 39. Starting vitrine_tests "[pc88]" for complete local coverage, then shared chips and allcores in order.

[x] vitrine_tests [pc88] 0, 355 assertions in 14 cases with local files. Checking shared [z80],[i8257],[i8275],[upd765],[ppi8255] next.

[x] Shared chip tests 0, 334558 assertions in 52 cases. Running [allcores] to check cross-core contracts and states.

[x] [allcores] exit 0, 2350 assertions. Building vitrine_cli for final model enumeration and SR 300-frame PNG check.

[x] CLI build and list-cores 0, ten choices reported with SR default. Starting --frames 300 --dump build/pc88-dump/f.png on SR.

[x] SR 300-frame dump 0, visually verified file question, cursor and function strip. Building vitrine to check the two frontend edits before CTest. The binding common brief caps CTest at -j 3.

[x] ninja-wt.cmd pc88 vitrine exit 0, desktop frontend compiled and linked. Starting ctest --test-dir build/win-msvc-debug -j 3 to verify the full suite.

[x] CTest -j 3 exit 0 in 4040.90 s, 1697 passed, 0 failed, 1 skipped (ffmpeg writer x264). Next verify diff, documentation, LF, licences and remove temporary captures.

git diff --check 0. Compared all 40 documented SHA-1s with firmware and all ten external/ymfm files with local originals, exit 0. Added SPDX to the separate ymfm licence notice and expanded the disk source path. Removing the verified build/pc88-dump directory and temporary files.

## Files outside src/cores/pc88

* `src/cores/CMakeLists.txt` and `src/cores/registry.cpp` build and register the factory.
* `src/devices/CMakeLists.txt` builds the shared chips, disk library and tape reader.
  `tests/CMakeLists.txt` registers all six test sources.
* Each of the following device directories contains `<name>.h`, `<name>.cpp`,
  `tests/<name>_tests.cpp` and `README.md`, with the last path component as the name.
  * `src/devices/video/upd3301` handles DMA text and attributes.
  * `src/devices/io/upd1990a` supplies the deterministic calendar.
  * `src/devices/sound/ymopn` connects both Yamaha chips to the synth and state archive.
  * `src/devices/storage/drives/pc80s31` emulates the disk computer and both drives.
  * `src/devices/storage/tape/formats/pc88_tape` decodes NEC serial recordings.
* `src/devices/storage/floppy/controllers/upd765/upd765.h` and `upd765.cpp`
  add opt-in NEC ready, drive status and transfer rate handling.
* `external/CMakeLists.txt` builds the unmodified vendor library in `external/ymfm/`.
  The files are `LICENSE`, `ymfm.h`, `ymfm_fm.h`, `ymfm_fm.ipp`, `ymfm_adpcm.h`,
  `ymfm_adpcm.cpp`, `ymfm_opn.h`, `ymfm_opn.cpp`, `ymfm_ssg.h` and `ymfm_ssg.cpp`.
* `licenses/MAME-pc8801-BSD-3-Clause.txt`, `licenses/ymfm-BSD-3-Clause.txt` and
  `THIRD-PARTY-NOTICES.md` record the sources, authors and terms.
* `src/frontend/app.cpp` chooses the monitor. `src/frontend/ui.cpp` and
  `ui/theme.rcss` size and colour the keyboard.
* `docs/README.md` indexes the machine and records decision 39. `docs/pc88.md`
  covers operation, maps, firmware and limitations. `docs/pc88-progress.md` tracks this work.

## Final checkpoint

All eight phases checked. Shell policy rejected recursive removal of the dump folder.
Removed only the enumerated capture files and then the empty directory, both exit 0.
The remaining work for higher fidelity is listed in [pc88.md](pc88.md), especially
bus timing, mixed-density disks and MA setup. No build or test is pending.
The desktop target was built, with visual verification done through CLI captures.
