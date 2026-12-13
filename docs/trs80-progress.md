# TRS-80 core: progress log

Branch `ds/trs80`. Checkpoints, newest last. Each line: what was done, the command run, its result, what is next.

1. Read `BRIEF-round3-common.md`, `CLAUDE.md`, `docs/code-style.md`, the MSX/PET/Einstein cores and the
   MAME `trs80*`, `trs_cas`, `dmk_dsk`, `trs80_dsk` references; confirmed the local firmware and media.
   Next: write the machine (keyboard, video, memory map, cassette port) and boot BASIC.

2. Wrote the machine (`trs80.cpp`, `keyboard.cpp`, `video.cpp`), the FD1771 variant of the WD1772 and its tests,
   and registered the core (registry, CMake, test list). Built with
   `powershell -Command './scripts/build.ps1 -NoTest -Target vitrine_tests'` (after unsetting the empty
   `GIT_CONFIG_COUNT`/`GIT_CONFIG_KEY_0`/`GIT_CONFIG_VALUE_0` the shared shell leaves in the environment, which
   breaks vcpkg's registry fetch). All three models boot: Level I straight to READY, Level II past MEMORY SIZE?,
   Model III past Cass?/Memory Size? after BREAK at power-on. `PRINT 6*7` shows 42 on all three.
   Next: media (tape, /CMD, disks).
3. Traced the Model I disk boot: the Level II ROM's cold start at &0690 reads sector 0 of drive 0 into &4200 and
   jumps when the FD1771 status is not &FF; the interface reads &FF with no disk and the drive-select latch starts
   on drive 0. Found and fixed (a) the data-bus polarity: direct, not MAME's XOR; (b) the FD1771's NOT READY bit;
   (c) Model I JV3/JV1 boots: TRSDOS 2.1 shows DOS READY and DIR lists the directory.
   Next: the Model III's disk boot.
4. Model III disk boot: fixed the FDC port writes at F0-F3 (they were missing), the DMK MFM stride (MFM is never
   doubled) and modelled the /WAIT on &F4 bit 6, clocking the FDC while the CPU is held. TRSDOS 1.3 now boots to
   its banner and the date prompt.
   Next: cassette and /CMD.
5. `.cas` decoder (slow and fast formats) and CLOAD test. The ROM's loader has two fixed DJNZ delays per bit; the
   acceleration moves the tape through them and through the edge waits, accounting for the loop passes. `CLOAD
   Magazine 79-06` loads in 209 frames accelerated and 1,431 real time, with identical RAM hashes. The `/CMD`
   loader now follows the loader's own rule (any record but 01/02 is a comment): 5,320 of the local 6,748 CMD
   files parse, and Space Raiders and 3-D Tic-Tac-Toe run.
   Next: docs, licensing, OSK and the full suite.
6. Added the port notices (MAME trs80/trs80m3/trs_cas/trs80_dsk/dmk_dsk, BSD-3-Clause), `THIRD-PARTY-NOTICES.md`
   and `licenses/MAME-trs80-BSD-3-Clause.txt`, `docs/trs80.md` and its index row, the `.osk.trs80` style and its
   key size. Open items: a game from a disk image, the ROM's SYSTEM loader, crt_monitor, the Model III's
   date/time scripting, the UART/printer, 1500-baud acceleration.
7. Test results: `vitrine_tests.exe "[trs80]"` 10 cases / 1,263 assertions pass; `"[wd1771]"` 4 cases / 24,331
   assertions pass; `"[floppy]"` 114 cases / 1,618,137 assertions pass; `"[allcores]"` and `"[testcore]"` pass.
   `vitrine-cli run --core trs80 --frames 300 --firmware-dir tests/data/local/firmware` runs the default model
   (digest 91d7201c77e9a87f). The full `ctest --test-dir build/win-msvc-debug -j 3` (1,202 cases) was started; it
   is slow on this shared machine and is still being polled as the work ends.
   Next: the open items in docs/trs80.md (a game from a disk image, SYSTEM, 1500 baud, crt_monitor).
8. The full ctest (1,202 cases) was started a second time in the background; it reached 40 cases in about ten minutes
   and held the test executable, so it was stopped by PID (ours) to finish the work. Instead the suites touching
   this work were run in one process: `[trs80]` (10 cases, 1,263 assertions), `[wd1771]` (4 cases, 24,331),
   `[floppy]` (114 cases, 1,618,137), `[allcores]` (1,128) and `[testcore]` (1,091), all passing.
9. A trace of the Model III's 1500-baud loader: the tape's edges do raise its interrupt (5,017 in 180 frames) and it
   enables only the rising edge on E0 (&01), but the decode still fails; the tape plays out and the ROM waits. Not
   solved, recorded as an open item with the trace.
