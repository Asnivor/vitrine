<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Acorn Archimedes progress

1. [ ] ARM2 execution, cycle trace, disassembly and chip tests in src/devices/cpu/arm/, src/devices/CMakeLists.txt and tests/CMakeLists.txt.
2. [ ] A310 in src/cores/archimedes/ with MEMC, IOC, VIDC, CMOS, firmware and boot tests. Register in src/cores/{registry.cpp,CMakeLists.txt}.
3. [ ] Keyboard, mouse, BASIC, mode tests, src/frontend/{app,ui}.cpp and ui/theme.rcss.
4. [ ] WD1772, ADF write-back, JFD and APD in src/devices/storage/floppy/formats/, game tests and VIDC stereo sound.
5. [ ] A305, A440, A3000 and /1 models, joystick, ARM3 cache and A5000, then ARM250 and A540 if feasible.
6. [ ] Debug, states, timing, visual and audio checks, full suite, docs/{archimedes,README}.md, THIRD-PARTY-NOTICES.md and licenses/ for ports.

## 19 December 2026

Read the research, project rules, common brief and style. Starting with the VLSI ARM cycle tables.
Use the worker's ninja-wt.cmd commands serially. No network or git writes. No builds yet.

ARM register banks, ALU, shifts, Booth timing and state fields drafted from VLSI chapter 2.
Table 7 describes a register shift as an internal second cycle despite the speed summary.
Report I and leave merging to MEMC. Table 10 leaves the next fetch N after STR.
Next implement arm.inl, disassembly, tests and CMake. No compilation yet.

Pipeline, execution, Link hooks, disassembler, device README and first chip tests registered.
About to run cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd archimedes vitrine_tests and check tags, then [arm].
No machine tests yet. ARM3 and ARM250 only select SWP so far.

- [x] Initial ARM2 implementation and disassembler compile. ninja-wt.cmd archimedes vitrine_tests exited 0.
  --list-tags exited 0 with [arm] and [allcores], no [archimedes] yet.
  vitrine_tests.exe "[arm]" exited 1, 92/93 assertions passed. SUBS PC,R14,#4 skipped the interrupted instruction.
  Fixed IRQ/FIQ to save the pending address plus four per Exception Entry and Exit. Expanded tests.
  Rebuilding vitrine_tests and rerunning [arm] now.

- [x] ARM2 instruction classes and disassembly tested. Rebuild exited 0, vitrine_tests.exe "[arm]" exited 0 (154 assertions, 16 tests).
  ninja-wt.cmd prints a vswhere.exe warning but Ninja compiled and linked successfully.
  Next implement MEMC inside src/cores/archimedes/ alongside IOC and VIDC. The planned models all use one core.
  No machine registered yet. Cache and CP15 remain for phase 5.

MEMC drafted from VLSI chapter 4, including appendix A DRAM pin wiring for the RAM probe.
The reset overlay follows p. 4-9 and CAM entries survive reset per p. 4-14. DMA requests are
charged at N+3S each. Refresh and precise I/O waits are outstanding. Added tests, CMake library,
docs index and decision 46. About to rebuild vitrine_tests, list tags and run [archimedes] then [arm].

- [x] MEMC standalone build and tests. ninja-wt.cmd archimedes vitrine_tests and --list-tags exited 0.
  [archimedes] exited 0 (68 assertions in 5 MEMC tests), [arm] exited 0 (154 assertions in 16 tests).
  Next IOC, VIDC and A310 firmware integration. Defer [allcores] until the factory is registered.

IOC registers, interrupt pins, four timers and KART transmit timing drafted to VLSI chapter 6.
Receive accepts a completed byte. No external keyboard or CMOS yet. Building vitrine_tests then [archimedes] and [arm].

- [x] IOC standalone. ninja-wt.cmd archimedes vitrine_tests exited 0, [archimedes] exited 0 (90 assertions, 8 tests),
  [arm] exited 0 (154 assertions, 16 tests). Combined IOC register and offset enums after MSVC C5054 in the tests.
  Recheck warnings at next build. Next VIDC display timing and palette.

VIDC display scan, border, palette, cursor and eight-channel StereoSynth output drafted from VLSI chapter 5.
Currently charges DMA at consumption, without the FIFO watermark, and uses 4:3 for the visible area.
No interlace or external clock yet. About to build vitrine_tests and run [archimedes] then [arm].

- [x] VIDC chip tests. ninja-wt.cmd archimedes vitrine_tests exited 0 without C5054, [archimedes] exited 0
  (102 assertions, 10 tests), [arm] exited 0 (154 assertions, 16 tests). Next register A310, wire bus and run firmware.

sha1sum (Get-ChildItem tests/data/local/firmware/archimedes/aa310_*).FullName exited 0.
All 35 hashes match aa310. Added firmware.inc, factory, machine bus, CMOS I2C RAM, state and debug services.
Seven ARM2 configurations differ by RAM so far. Keyboard, floppy and real-time clock not connected.
About to build vitrine_tests, run [archimedes], [arm], [allcores], build vitrine_cli and inspect boot.

- [x] Core registered. ninja-wt.cmd archimedes vitrine_tests, [archimedes] (102 assertions),
  [arm] (154) and [allcores] (2679) all exited 0. Fixed C4244 on byte fill and C4805 on I2C sampling.
  Building vitrine_cli now. Check list-cores, then dump A310 RISC OS 3.11.

vitrine_cli build, list-cores, run --core archimedes --sync model=aa310 --frames 600 --firmware-dir
tests/data/local/firmware --dump build/archie-check/f.png exited 0. Frame 600 solid red, WAV header 11.98085 s.
Lua register sampling and CLI disassemble exited 0. R6=&1009 in POST failure loop &03801EA0.
Bit &1000 set at &038016E4 after IOC mask test &03802A48. Changed IOC word writes to D23:D16.
Rebuilding CLI and rerunning trace then dump. Scratch build/archie-check must be removed after checks.

CLI rebuild and 150-frame trace exited 0. 600-frame dump with trace exited 0. Inspected frame 600,
RISC OS 1024K / Acorn ADFS / No keyboard present - autobooting. PC near &038E2D24.
Next connect keyboard protocol per A3000 TRM pp. 14-18. Reuse BBC Micro Mouse X/Y relative axes.

Keyboard and mouse connected to KART. Added controller buttons, axes, bindings, rows and lamp service.
Using a protocol implementation, no 8051 source. Need to verify key map and add UI styling.
About to build CLI and inspect a 300-frame A310 run with keyboard.

CLI build and 300-frame run exited 0. Frame 245 shows a text cursor, 300 is black during mode change.
Run to 600 with PC sampling to check desktop.

600-frame CLI run with keyboard exited 0. Inspected 400 (pointer), 500 (RISC OS 3 splash)
and 600 (SWI &706F74 not known). Next sample vector 8 through Lua starting at frame 500 and save a temporary state.

Lua vector hook found PC &0388644C, frame 515. The probe then hung (CPU time stationary at 23.09375 s).
Get-CimInstance denied (1). Get-Process and state file times identified my CLI PID 2208, Stop-Process -Id 2208
exited 0, probe exited 1. Disassembly shows execution entered the Desktop_TaskManager string.
near.lua saved state after frame 515 (0). Next trace one frame from that state without the debugger callback.

One-frame trace exited 0. &038FE5C4 LDMIA R13!,{R0-R14}^ needs supervisor R13 updated.
The next LDM at &038FE5CC was loading user R0 as PC. Applied correction to LDM only, added chip test.
Building CLI and running desktop.lua for 250 frames from welcome.state, then verify cold start.

Rebuilt CLI and ran desktop.lua (both 0). Inspected RISC OS 3.11 desktop with drive :0, Apps and task manager at frame 750.
Next basic.lua sends F12, BASIC and PRINT 6*7 from the saved desktop through joypad.set.

basic.lua and caps.lua exited 0. Inspected F12 * prompt and ARM BBC BASIC V 1.05.
Lowercase print produced Mistake. Pressing Caps Lock then PRINT 6*7 produced 42, visually verified.
Next modes.lua from basic.state to inspect MODE 0, 12, 13, 15 and 28.

modes.lua exited 0. Inspected MODE 0, 12, 13 with 42 and MODE 15 and 28 rejected by the OS in this configuration.
ADF, JFD and APD support added under shared formats/acorn with MAME BSD licence and notice. Starting vitrine_tests
build and [archimedes], [arm] for format tests and the user-bank fix. WD1772 and media slots still pending.

- [x] Format layer compiles. ninja-wt.cmd archimedes vitrine_tests (0), [archimedes] (0, 126 assertions in 13 tests),
  [arm] (0, 160 in 17). Both ADF sizes round trip and a local track decodes from each format.
  Next WD1772 controller and MediaBay. CLI scratch states predate floppy support.

Connected WD1772 to IOC bank 1 and external latches A/B (Acorn 500/R200 TRM pp. 1-5 to 1-8).
Added drive_0, activity, queued media and state version 2. ADF D/E is writable. JFD, APD and SCP
are read-only. Added an upper-head sector read and write-back test. Building vitrine_tests then
[archimedes] and [arm]. Older CLI scratch states are no longer compatible.

- [x] WD1772 read, write and ADF export verified. ninja-wt.cmd archimedes vitrine_tests exited 0,
  [archimedes] exited 0 (139 assertions in 14 tests), [arm] exited 0 (160 in 17).
  Next build vitrine_cli, check list-cores and exercise software via drive_0.

vitrine_cli build and list-cores exited 0. Slot number 0 (drive_0) per CLI parser and Floppy::slots().
Trying Repton 3 TOSEC ADF with RISC OS 2.01 and Shift held for the first 180 frames, boot.lua screenshots every 100.

Repton 3 (1988)(Superior Software).adf, aa310 rom=201 CLI 600 frames with boot.lua exited 0.
Frame 500 shows CH."!Config" and *REPTON3. Frame 600 shows the top of the title in colour.
Rerunning 1000 frames with --dump to check the completed title and sound.

- [x] Repton 3 ADF title. CLI 1000 frames plus dump exited 0. Inspected full colour menu with Game and Editor.
  Python wave header check (0) reported 958594 stereo samples at 48 kHz (19.97071 s), peaks -14332 to 12669,
  final second peak 8249. Next Shift boot TOSEC Hoverbod JFD using RISC OS 2.01.

Hoverbod JFD boot.lua 900 frames exited 0. Frame 900 shows Minerva Software Config Utility requesting
a writable boot disc. Trying Fireball II JFD on aa310 rom=201.

- [x] JFD title. Fireball II rom=201 900-frame run exited 0. Inspected the shaded title and copyright line.
  Added frontend AKF12 bezel (Philips geometry approximation) and OSK colours and size. GUI unbuilt.
  Next MAME software list Repton 3 APD, same Shift boot as ADF, 1000 frames.

- [x] Repton 3 APD CLI exited 0. Inspected full game/editor selection picture at frame 1000.
  Next cold.lua to check aa310 RISC OS 3.11 desktop, F12 and BASIC from reset on state version 2. Then other models.

- [x] aa310 default ROM 311 cold.lua exited 0. Inspected desktop and BASIC answer 42 at x=160 y=256.
  Extracted the two 8x8 digit masks from that PNG for a regression test. Next aa305 with RISC OS 2.01.

aa305 rom=201 cold.lua exited 0. Inspected RISC OS 2 desktop, *BASIC in upper case and
lowercase print after Caps Lock (Mistake). Test should use lamp state. Checking 4 MB aa440 on 311 next.

aa440 rom=311 cold.lua 900 frames plus typing exited 0. Inspected desktop and 42.
Next add boot, keyboard, mouse and deterministic replay tests for the ARM2 models and local disc title checks.

Added archimedes_tests.cpp registered in tests/CMakeLists.txt with [archboot] and [archdisc] subfilters.
About to build vitrine_tests, then run [archimedes] including seven cold boots and three games. Expect several minutes.

ninja-wt.cmd archimedes vitrine_tests exited 0. [archimedes] exited 1 after 194/195 successful assertions.
aa305 on 2.01 has 287 visible lines instead of 288. Six 3.11 models passed desktop, mouse, replay, Caps and 42.
All three disc title tests passed. Running aa305 cold.lua again without toggling Caps to check exact positions.

aa305 caps=on cold.lua exited 0. Inspected 42. Pillow confirmed 832x287 with identical glyph and pointer positions.
Updated test height for 2.01. Next build tests and run [archboot] -c aa305, then check Arthur and default ROM behaviour.

- [x] Updated test build and vitrine_tests.exe "[archboot]" -c aa305 exited 0 (6 assertions).
  Next cold.lua aa310 Arthur 1.20 and a startup image check.

aa310 rom=120 cold.lua exited 0 but Arthur desktop stopped at line 22780 with “Naff RTC month”.
The CMOS files contain no initial clock date. Set 1 Jan 1988 and clock PCF8583 in centiseconds with calendar rollover.
Rebuilding CLI and retrying Arthur 1.20 now. CMOS section v2.

CLI build and aa310 rom=120 cold.lua exited 0. Inspected blue Arthur desktop with drive, diary, clock and Exit.
F12 leaves this desktop unchanged. Next save Arthur desktop and test mouse movement to Exit.

- [x] Arthur 1.20 arthur.lua and both exit.lua runs exited 0. Inspected the pointer, Exit to the * prompt,
  BBC BASIC V 1.02 and PRINT 6*7 answering 42. Next ARM3 cache and CP15 per VLSI chapter 3.

Implemented ARM3 CP15, 4 KB virtual cache, SWP bypass and serialised replacement state.
The manual gives no random sequence. Using deterministic replacement. No overlapped fill execution yet.
Building vitrine_tests then running [arm] including new cache traces.

- [x] ARM3 cache device build and [arm] exited 0 (177 assertions, 20 cases).
  Next A5000 firmware, clock and machine wiring.

sha1sum aa5000_* exited 0, all 13 hashes match aa310.cpp and aa310 equivalents. Added alternate filenames,
2 MB model, fractional 25 MHz clock and IOEB ID reads. Building CLI and starting aa5000 311 cold.lua before FDC integration.

CLI build and aa5000 311 cold.lua (start 500) exited 0. Inspected desktop and BASIC 42.
No floppy icon yet. Next 82C710 floppy and HD drive.

Temporarily tracing first 160 expansion reads/writes in archimedes.cpp to verify address decoding and register lanes.
Building CLI then running 450 frames aa5000. Remove trace before final check.

Trace CLI build exited 0. 450 frames completed but PowerShell stderr redirection returned 1 (NativeCommandError).
RISC OS 3.11 &03821BE4 configures Super I/O at four-byte intervals. Removed tracing. Integrated Upd765 DRQ,
IL4 and FH0, 82C710 floppy ports, DACK and TC, HD media. Building tests then [a5000], then CLI and startup check.

- [x] vitrine_tests build and [a5000] exited 0, five assertions including exact 1024 bytes and normal TC.
  Building vitrine_cli then aa5000 cold.lua start 500.

CLI build and aa5000 cold.lua exited 0 but still no drive icon. Dumping the ROM's identification routine
with the new ARM disassembler via temporary code in archimedes.cpp. Next CLI build and one frame.

CLI build and 1-frame disassembly run exited 0. RISC OS 3.11 &03821C7C expects 55 read back from
the serial scratch register at &03010FFC before flagging Super I/O present. Removed dump, added register.
Building CLI and retrying aa5000 311 cold.lua.

CLI build and cold.lua exited 0. BASIC still works, changed boot timings but drive icon still absent.
Tracing 82C710 accesses on stdout during 350-frame run to check reset and drive sensing. Rebuild CLI first.

## 19 December 2026, main session

The worker stopped at its usage limit with the A5000's drive missing; the main session took over. Reviewed and merged the
tree (trace code removed, clang-format, the bezel's badge to Vitrine's), then fixed the A5000's floppy: the 82C710's
reset interrupts for all four units, the index pulse on IOC IF, ST3's two-sided bit, the data-rate check and the ARM3
cache's DMA overlap (docs/archimedes.md). Added the A540, the A3010, A3020 and A4000 (ARM250, 82C711, joystick ports)
and IPF. The ARM250 machines' keyboard remains open.
