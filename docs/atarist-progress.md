<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Atari ST progress

1. [x] STFM machine, Moira bus, firmware and registration (src/cores/atarist, cores CMake and registry, tests/CMakeLists.txt).
2. [x] GLUE, MMU and Shifter in core, colour and mono desktop dumps.
3. [ ] Shared devices/io/mc68901, devices/cpu/m6801 HD6301, ACIAs and IKBD, frontend/ui.cpp and ui/theme.rcss.
4. [x] Core DMA and WD1772, devices/storage/floppy/formats ST/MSA/DIM, write-back and boots.
5. [ ] YM2149, audio duration, rasters, border tests and STX.
6. [ ] Mega ST and STE, core blitter and DMA sound, shared devices/sound/lmc1992. Mega STE if time permits.
7. [ ] Replay, debug services, presets, frontend/app.cpp, docs/atarist.md, docs/README.md, notices, licences and full suite.

## 21 December 2026

Read the research and build rules. Start with the STFM reset and bus. Use ninja-wt.cmd sequentially. No network or commits.

Computed ST hashes with Git's sha1sum (exit 0). Added MC68901 timers, GPIP and priority arbitration with tests.
USART receive is byte-level only. Added build and registry entries. Next implement the machine and build them together.

STFM first implementation present. All 18 single-file ST 1.00–1.04 hashes match MAME. Scanline renderer,
Moira serialization and hooks, MFP, PSG, ACIA and empty FDC wired. No IKBD or disc transfer yet.
About to build with cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd atarist vitrine_tests (called tests build below).

Tests build exit 1. Fixed protected sync access, audio span assignment and Rational casts. Rebuilding vitrine_tests.

[x] First STFM build exit 0. vitrine_tests.exe --list-tags confirms atarist, mc68901, allcores. Running these in order.

vitrine_tests.exe [atarist] exit 0 (3 assertions), [mc68901] exit 0 (8), [allcores] exit 0 (2914). Next ninja-wt.cmd atarist vitrine_cli then list-cores and 600-frame dump.

[x] CLI build and list-cores exit 0. 520stfm TOS 1.04 600-frame dump exit 0. Viewed frame 600, green GEM desktop with menus and pointer but no drive icons. Python wave duration 12.003125 s. Next inspect 1040 mono and WD1772 drive wiring.

1040stfm monitor=mono 600-frame dump exit 0. GEM high resolution visible, menu appears inverted. No drive icons on either machine. Add physical drives, DMA and sector formats before returning to input. TOSEC games folder has no MSA, use round-trip from local ST.

Added two 3.5-inch drives, byte DRQ DMA (FIFO timing outstanding), ST/MSA/DIM and existing flux readers, sector export and MSA test. Reversed mono polarity pending recheck. About to rebuild tests and rerun focused tags.

Build exit 1, fixed FloppyDrive explicit initialisation. Retrying tests build.

[x] Floppy support builds, exit 0. [atarist] 7/7 and [mc68901] 8/8 assertions exit 0. Next [allcores], CLI build, list-cores and repeat desktop dumps with drives attached.

Allcores 2914 assertions exit 0, CLI build and list-cores 0 (list shows no slots, use 0 for A). New 520 dump exit 0 but white frame at 600 with empty drives. Trace to 1800 frames to distinguish hang from drive timeout.

Trace exit 0. PC $fc1566–72 polling GPIP5 repeatedly through frame 1800. Check with Super Sprint inserted via --media 0, 600 frames, then inspect WD1772 commands.

Super Sprint first path exit 1, corrected nested [ST]/title/title.st exit 0 but frame 600 blank. Lua fdc.lua trace stalled with CPU time frozen, stopped own verified PID 27888 (exit 1). WD accesses show 0x80 reads from frame 108. Next use frame sampling only for game and check empty-drive WP.

[x] Lua frame sampling to 1800 with Super Sprint exit 0. Inspected title with race car, logo and 1986 copyright. Added empty drive write-protect sensing per Hatari fdc.c, HD6301 opcodes and MAME cycles_63701 from local adam/mame/m6801.cpp. sha1sum keyboard.u1 matches MAME. Integrating real IKBD, not built yet.

IKBD connected, including keyboard.u1, joystick switches and quadrature. MAME notices and HD6301 test added. Next build vitrine_tests, check [atarist], [mc68901], M6801 consumers and [allcores].

[x] HD6301 and IKBD build exit 0, [atarist] 21 assertions, [mc68901] 8, [m6801],[mc10],[adam] 5200 in 42 cases, all exit 0. About to run [allcores], build CLI and recheck GEM.

[allcores] 2914 exit 0. CLI build exit 0 and 600-frame colour dump exit 0, still white. Next sample D6 D7 and 200 Hz clock through frame 2400 to diagnose empty drive.

Empty trace 2400 frames exit 0. TOS repeats seek with verify $17 and no index. Shorter execution-hook script also hung after script ended, stopped own confirmed PID 11452, exit 1. Use client.exit and no exec hooks. Next check mouse on blank formatted ST in A.

[x] Blank FAT12 720K ST with --media 0 reached colour GEM frame 200, phystop $80000, drvbits 3. mouse.lua first exit 1 (axes require joypad.setanalog), then exit 0. Confirmed movement visually. Double-click exit 0: frame 401 (-126,-74), frame 402 axes zero, Mouse Left down 420-422 and 427-429. Inspected frame 500 showing A:\ window. Next check 1040 mono and later empty-drive frames, MSA and DIM.

1040 mono with blank exit 0, phystop $100000, inspected GEM icons and white menu. Diskless exit 0 stopped at PC $aa66 frame 2750 after verify loops, still white. Repeat through 3600. Next automated desktop replay and media checks.

[x] Diskless 3600 frames exit 0 and inspected GEM desktop with icons. No hang, long no-index timeouts. Added controller-driven double-click and both STFM replay tests, frontend monitor selection, approximate bezels and keyboard theme. About to rebuild and run [atarist].

Build exit 0. [atarist] 28 assertions in 4 cases including both replays and double-click exit 0. [mc68901] 8 exit 0. Next check local DIM and MSA conversion against current CLI, then improve raster timing.

9 Lives DIM boot exit 0, inspected Empire intro waiting for keyboard. Generated MSA from Super Sprint in build/stcheck. Next drive the trainer with Space/N then test converted MSA.

[x] 9 Lives on DIM with Space/N exit 0, inspected title frame 2100. Super Sprint converted MSA exit 0, inspected title frame 1800. Replaced scanline sampling with mode compares, palette sampling inside plane groups, HBL/VBL positions and Timer B edges based on Hatari video.c Video_InitTimings. Added MultisyncTimebase. About to build and run [atarist] again.

Raster build and [atarist] exit 0 (28). Added STX v3 reader with track angular positions, raw background, per-bit weak masks and CRC status. Variable sector timing still missing. Next rebuild, run tests in order, rebuild CLI and inspect Dungeon Master and Xenon 2.

[x] STX builds. vitrine_tests build 0, [atarist] 32 assertions, [mc68901] 8 and [allcores] 2914 all 0, CLI build 0. Next 1800 frame media traces, screenshots saved under build/stcheck.

[x] Dungeon Master STX on 1040 reached gold and red title frame 1800 exit 0. Protection progression unverified. Xenon 2 STX black at 500 then CLI Unknown exception exit 1, investigate CPU fault. Next Cuddly Demos and Mindbomb.

The Cuddly Demos ST exit 0 at 1800, title and twisting graphic visible, no confirmed overscan. Mindbomb ST exit 0 but black and PC stuck $fc9374, failed. Next implement Mega ST with core-local blitter and shared RP5C15, then STE.

Mega ST 1, 2 and 4 MB wired. RTC starts at fixed 1989-04-06. Blitter advances a transfer per slot, CPU yields between instructions, exact arbitration delays pending. Added shared grant test. About to rebuild tests, run [atarist] and check Mega ST.

Resumed after Mega ST vitrine_tests build exit 0. Previous test output lost, rerunning [atarist], [mc68901], [allcores] and CLI build sequentially.

Mega ST focused runs exit 0 (167, 8 and 2914 assertions). CLI build and list-cores exit 0. About to check --sync model=megast with blank.st and mouse.lua.

[x] Mega ST default 2 MB CLI mouse.lua exit 0. Inspected frame 400 GEM desktop, phystop $200000. Frame 500 shows open window but label and buttons partially black, investigate redraw. sha1sum exit 0 on 11 STE TOS files, all matched MAME. Confirmed reset vectors at $e00030. Next STE ROM, video, DMA audio and LMC1992.

Added 520ste/1040ste, TOS 1.06 and 1.62, 12-bit colour, pixel offset and line width, DMA sound and LMC1992. Enhanced joystick reads still open. Next ninja-wt.cmd vitrine_tests and focused tests.

STE build 0, [atarist] 171 assertions in 7 cases including LMC1992, [mc68901] 8, [allcores] 2914, all exit 0. About to rebuild CLI and run blank.st mouse.lua for each STE.

CLI and list-cores 0. 520ste mouse.lua 0 reports $80000 and both drives, white at 500. PC $e00758 in TOS 1.62 ACSI GPIP5/200 Hz timeout loop. Trace through 1800 and check 1040ste.

520ste 1800 frames and 1040ste 1050 frames CLI exit 0, inspected GEM, 1040ste window had same black labels as Mega. Added ROM reads for blitter font copies, enhanced joystick row selects per Hatari joy.c, DMA sound test and all five models to desktop replay. Next build tests and rerun [atarist] (several minutes).

[x] Tests build 0, [atarist] 193 assertions in 8 cases pass including all five replays and title bar, [mc68901] 8 and [allcores] 2914 pass (all exit 0). Next CLI build, confirm redraw visually and test STE demo.

CLI build 0. 4 MB Mega mouse.lua 0: inspected open window with all glyphs and $400000 detected. Grotesque 1040ste trace 1800 exit 0 at desktop, disc contains OMEGA_92.PRG and OMEGA.TXT. Next launch via double click.

1040ste Grotesque desktop.lua exits 0, clicked OMEGA_92.PRG, out of memory in GEM. Read OMEGA.TXT which requires AUTO for 1 MB machines. build/stcheck/auto.py exit 0 created temporary copy auto.st with AUTO folder. Next 3600-frame auto.lua run.

auto.lua 3600 frames exit 0. PC $aba8 in unpacker, still white. Next extend to 5600 with state capture every 400 from 3600.

5600-frame Grotesque AUTO run exit 0. Black at 4800 and 5600, loop $ac78 waits for VBL, D0 advances every frame after state restore (check.lua exit 0). Next dump 600 from state to inspect WAV and sample playback.

Grotesque 600-frame dump from auto5600.state exit 0. Python wave exit 0 measured 12.003146 s and sample range -18298 to 18787. Black video. GPIP7 handler $ef64 at vector $13c drives picture sequence. Fixed missing XSINT edges when DMA repeat reloads. Next tests build, focused DMA test, CLI build and replay from auto4400.state.

[x] Both builds exit 0, STE sample* 10 assertions exit 0. Grotesque state 4400 + 600 exit 0 and inspected Omega graphic. Python wave reports 12.003146 s and sample range -17655..17255. Next Hatari test programs via generated FAT12 AUTO discs, bus error regions and Shifter counter accuracy.

Updated docs, index decision 52, CPU README, licence and notices. Added generated FAT12 AUTO/START.PRG disc support, Ricoh/IMP/STE byte and word bus regions from Hatari tests, PSG wait and counter compensation. Local hardware tests compare written TXT via host. About to rebuild vitrine_tests and run [atarist-hardware].

Hardware tests build 0. [atarist-hardware] exit 1 (15/16 assertions). All cyccheck timings and both ST buserr programs matched. Blitter differed for one-word NFSR transfers. Added last bus word and two final shifts from Hatari Blitter_ProcessWord, GPL notice and credits. About to rebuild, test [st-blitter], build CLI and run flixfull.prg.

22 December. Resumed. Build tests and CLI exit 0 and [st-blitter] 4 assertions exit 0. flixfull.prg 500 frames exit 0, image striped horizontally with right edge blank instead of full vertical bars. Next correct the number of words fetched with both borders open.

Added temporary GLUE write trace at line 100 to measure flixfull sync and resolution positions. About to build CLI and replay screen.lua.

CLI build and screen.lua exit 0, no trace as probe landed at the joystick latch. Moved probe to the Shifter, rebuilding CLI and replaying 300 frames.

CLI build and 300 frames exit 0. Measured high/low at 504/4, 60/50 at 368/376, stabilizer 436/448. Removed probe. Delay sync by one bus transfer, end open DE at HSYNC (period minus 50), return unfetched plane words on STF. Next CLI build and screen.lua.

[x] CLI build and screen.lua 300 exit 0. Inspected straight blue-to-white vertical bars across all four edges of the 768x480 crop. Added [st-screen] to check periodicity and every row, made generated PRG discs read-only. Next vitrine_tests build, [st-screen] then hardware and regular suites.

vitrine_tests build exit 0. [st-screen] exit 0, 482 assertions. Running [atarist-hardware] across all five local reference binaries.

[x] [atarist-hardware] exit 0, 498 assertions in 5 cases including cyccheck, both buserr reports, blitemu and flixfull. Results in docs/atarist.md. Running [atarist], [mc68901], [allcores] in sequence.

[atarist] 197 assertions, [mc68901] 8, [allcores] 2914, all exit 0. Next rebuild CLI, replay Xenon 2 STX, Mindbomb and Syntax Terror on 1040stfm with trace.lua for 1800 frames each.

CLI build 0. Xenon 2 STX trace exit 1 after frame 500, PC $4030c, black frame. Temporarily report exception type, PC and stack pointer around execute. Rebuild CLI and rerun before demos.

Diagnostic build 0. Xenon 2 exit 1 with secondary bus error $a93166, PC $d7a93164 SP $7fff8. Its STX has a 17073 us sector on track 0, all 512 fuzzy masks $ff. Removed diagnostic, implement MC68000 double bus fault halt on secondary BusError escaping Moira. Next CLI build then Mindbomb and Syntax Terror.

CLI build 0. 1040stfm trace.lua runs 1800 exit 0 each. Mindbomb reached the Lost Boys intro with scrolling text. Syntax Terror black, PC $02fc0b50 from frame 200. Next preserve STX sector read durations and revision 2 timing blocks on MfmTrack and schedule WD1772 DRQ accordingly.

Added optional MfmTrack field timings, WD1772 read delays, STX duration and revision 2 block table parsing, credits and tests. About to rebuild vitrine_tests (shared header) and check [atarist] and WD1772 tags.

vitrine_tests build 0, Pasti* 9 assertions exit 0, --list-tags exit 0. Running [wd1772], [atarist], [mc68901], [allcores], then CLI build and Xenon 2.

[wd1772] 1,241,228 assertions, [atarist] 202, [mc68901] 8 and [allcores] 2914 all exit 0. Rebuilding CLI and rerunning Xenon 2.

[x] CLI build and Xenon 2 STX 1800 exit 0. Loader now progresses through $401f6 to $417f4 and displays animated A BIT lettering after sector timing fix. Next xenon.lua 4000 frames to inspect title.

[x] Xenon 2 STX xenon.lua exit 0, inspected title with INSERT OTHER DISK at 4000. Disc 2 unavailable in local TOSEC. Updated docs. Next MC68901 transmit and receive frames with Timer D output, tests and state.

Implemented MFP serial shifters, separate buffers, Timer D clock link for ST, loopback, status/interrupts and state version 2. Added two serial tests. Rebuilding vitrine_tests then running [mc68901] first for immediate feedback.

vitrine_tests build 0 and [mc68901] 23 assertions in 4 cases exit 0. ctest -N lists 1965 tests. Next regular suites, CLI build and verify GEM medium via temporary DESKTOP.INF.

[atarist] 202, [mc68901] 23 and [allcores] 2914 exit 0. Python medium.st creation exit 0. Rebuilding CLI and checking medium desktop at frame 500.

[x] CLI build 0, medium.lua exit 0. Inspected GEM at 500 on 1040 STFM with #E 18 12, $ff8260 = 1. Updated status. About to run full CTest with -j 2 in build/win-msvc-debug. No concurrent commands.
