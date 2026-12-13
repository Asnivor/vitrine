<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MSX2 work log

1. [x] Shared V9938 ports, scanlines, sprites, commands and tests in src/devices/video/v9938/, tests/CMakeLists.txt.
2. [x] V9958 extensions in the same device.
3. [x] Models, slots, firmware, mapper in src/cores/msx/msx.cpp, firmware/msx/ and shared src/devices/rtc/rp5c01/.
4. [x] Disk controllers in src/cores/msx/ and boot checks.
5. [x] TOSEC checks and mapper fixes.
6. [ ] Optional OPLL if time permits.
7. [x] Machine tests in src/cores/msx/tests/ and ordered verification.
8. [x] docs/msx.md and docs/README.md.

Read core rules, MSX overview and TMS interface. Preserve MSX1 by dispatching to the existing chip. Next write an independent header-based VDP and tests from Yamaha documentation. No build yet.
Decision: use MAME BSD command costs (13662 units/line) with attribution. scripts/build.ps1 always invokes configure, so use its VS environment and build-only invocation for the existing preset to respect no reconfigure. Keep tests in device folders included by the existing MSX test translation unit. Drafting V9938 in memory.
VDP header, README, licence, tests drafted. V9958 wait and pointing devices absent, timing and sprite priority approximate. About to build with cmake --build --preset win-msvc-debug --target vitrine_tests (B below), then run vitrine_tests.exe "[v9938]" to check command and raster cases.
B exited 1 twice, configured WinGet Ninja failed to launch (operation not permitted). Trying VS bundled ninja -C build/win-msvc-debug -j 4 vitrine_tests (N) against same generated files.
N exited 0. [v9938] exited 1 (47/50 assertions), corrected LINE initial error and Graphic 5 colour expectation. Rebuilding N and rerunning [v9938] before integration.
- [x] 1–2 initial V9938/V9958 implementation. N 0, [v9938] 0 (3 cases, 50 assertions). Mode and sprite accuracy, R25–27 and interlace still need validation. Next identify ROMs and implement RTC and machine integration.
- [x] Firmware declarations and SHA-1 tables, six C-BIOS files copied. tests/data/local is a junction to protected main checkout, copy to local firmware denied. Tests will resolve systemroms directly. MAME confirms HB-F1XD has WD2793 in 3-0, RAM 3-3. Reference msx2.cpp lacks plus models, using named dumps and shared identical sub-ROM. Next RTC and machine wiring, unbuilt.
RTC header, README and replay test ready. Running N then [rp5c01] for leap day and restore, also checking firmware declarations compile.
- [x] RP5C01 device and test. N 0, [rp5c01] 0 (4 assertions). Next integrate devices, model setup and mapper into msx.cpp, then test BASIC.
MSX2 models, mapper, RTC save RAM (reserved hash 0), Kanji and VDP port wiring drafted. FS-A1WX currently uses WD placeholder, optional suites omitted. Running N then [msx2] to verify screens, replay and typed BASIC.
- [x] N 0, [msx2] 1. C-BIOS all 3 screens and replay pass. NMS8245, FS-A1, HB-F1XV BASIC gave 42. HB-F1XD and FS-A1WX timed out after 650 frames. Investigate FDC and drive waits next.
ROM access patterns confirm Sony XV and XD both use WD, WX uses TC. Added shared Upd765 register adapter (disk.cpp/h). Running N then MSX2 BASIC test with 950-frame timeout and PC diagnostics.
- [x] N 0, vitrine_tests.exe "MSX2 BASIC*" 0 (5367 assertions). All five original models typed PRINT 6*7 and found 42, including WX with TC. XD needed longer timeout. Next TOSEC disks and cartridge beyond title.
Added temporary [.msx2probe] in msx_tests.cpp and kernel SHA override for DOS2 bank at 6000. Running N then probe for Aleste ROM/DSK, 28 MSX-DOS Utilities and DOS2 kernel+disk, including TC. Replace probe with regression tests after inspecting output.
N 0, [.msx2probe] 0 (archive checks). Aleste Konami ROM on FS-A1 changed from SCREEN 8 to SCREEN 5 after Space, line IRQ and second page by ~1100. Aleste DSK on 8245 reached SCREEN 8 title. DOS 2.20 kernel + disk on 8245 reached A:\>. 28 Utilities stuck at F0D8, WX Aleste blank at frame 1200. Next inspect DOS files, TC and game progress.
Corrected S2 horizontal retrace stuck high, Graphic 7 page bit and fixed sprite palette. Running N then [.msx2probe] again for Disk Cache DOS1 disk, WX and Aleste title/start at later frames.
N 0, second [.msx2probe] 0. Disk Cache for MSX Games booted to its cache menu. Aleste gameplay visible on FS-A1 after Space, WX DSK still failed. Found Panasonic CR1 terminal count pulse at ROM 79CA and wired it to Upd765. Replaced probe with local assertions. Next N and [msx2][disk] to check DOS prompts and both controllers.
N 0, [msx2][disk] 2 (41/43). 8245 Aleste and DOS2 pass, WX still fails, Disk Cache ESC blank. Added temporary exec-hook diagnostics and longer DOS wait. Running N then filtered WX section.
N 0. Filtered WX and DOS1 tests both 1. WX trace proves boot sector executed at C01E and later reads after TC fix. Removed trace. Trying longer 1600 frames and Driver Loader v1.00 (MSXDOS.SYS, COMMAND.COM, no AUTOEXEC.BAT) for DOS1. N then [msx2][disk].
N 0, [msx2][disk] 2. WX now in Graphic 7 at 1600 but blank at sample (fades), checking interval for title >20000 pixels. Driver Loader blank too. N then DOS1 diagnostics and WX title check.
N 0, DOS1 1 and WX 1. PC F0DA polling BFF8 shows DOS1 requires page-2 disk mirror. Implemented it for MSX2. Running N, DOS1 then WX with PC samples for late title.
- [x] DOS 1 Driver Loader reached A>, N 0, MSX2 DOS* -c "MSX-DOS 1" 0. WX test 1, PC stuck at 0038 after frame 1550. Need inspect bus and slot selections during Aleste loader, not just a fade.
Temporary WX step history in disk test, N then MSX2 Aleste DSK* -c FSA1WX for first repeated RST 38.
N 0, WX section 1. Control returns from FDC interrupt hook through FDA3 into BIOS text at 3F0A. N and WX section to check stack, RAM hooks, code at 4000.
N 0, WX 1. Aleste disk reaches game at 4031, sets SP F197 over Panasonic driver workspace at F16B. FD9F timer hook decrements return data on that stack. Treat this conversion as incompatible pending hardware comparison. Removed diagnostic, testing DOS1 Driver Loader on WX instead. Detached phantom second TC drive. N and [msx2][disk].
- [x] N 0, [msx2][disk] 0 (42 assertions/2 cases). Driver Loader DOS1 prompts on WX and 8245, DOS2 prompt on 8245, 8245 Aleste DSK. Next more VDP coverage, RTC persistence, mapper and full verification. No OPLL yet.
V9958 scan pp. 6–8 confirms WTE (stall next port on pending VRAM access, estimated 8/24 dots) and CMD (G7 addressing). Added both, CC groups/TP, scroll and more device tests. N then [v9938] and MSX2 Aleste cartridge test.
- [x] N 0, [v9938] 0 (75 assertions/8 cases), MSX2 Aleste passes* 0 (13 assertions). Next inspect MSX2+ set, add RTC and mapper integration regression and finish docs.
Added synthetic C-BIOS cartridge to test FE readback and B4/B5 save RAM reset/restore, and temporary HB-F1XV F-1 Spirit MSX2+ opening disk measurements. N then "MSX2 mapper*,MSX2+ F-1*".
N 0, "MSX2 mapper*,MSX2+ F-1*" 0 but F-1 stayed in mode 0 so non-backdrop alone inadequate. FE and battery tests passed. Added MSX2+ F4 cold-start latch per BIOS at 146A (inverted on Panasonic). N then F-1 with PC and screen diagnostics.
N 0, F-1 on HB-F1XV 1, stuck at 0039. Testing F-1 on WX and DOS1 on both Sony machines to isolate controller and slot issues. N, MSX2+ F-1*, MSX2 DOS* -c "MSX-DOS 1 HB*".
N 0, F-1 failed on WX too (1). Both Sony DOS1 sections passed individually (10 assertions each, wildcard -c matched none). Trying Twinkle Star on XV for V9958 software check. N then "MSX2+ Twinkle*".
N 0, MSX2+ Twinkle* 0. Twinkle Star on HB-F1XV switches to Graphic 6 around 500, draws 7042 foreground pixels and loops at 908D. Next finalize assertion, correct VDP edge cases, run required ordered verification. Optional FM deferred in favour of validation.
Finalized Twinkle Star Graphic 6 test, automatic fallback, state version and validation, power-on frame origin, blink/colour masks, field replay test. Running N and [v9938] before full sequence.
- [x] N 0, [v9938] 0 (9 cases, 81 assertions). Next update docs and run ordered full verification using N for the no-configure build.

- [x] docs/msx.md section 12, index, notices, firmware and device READMEs updated. Ticks indicate functional checkpoints subject to listed limitations.
- Ordered final verification starting. Using VS DevShell and bundled Ninja (N) to build vitrine_tests with -j 4. The requested wrapper invokes configure and the configured WinGet Ninja failed to launch. No configure or changes to build scripts. Then [msx], [v9938], [tms9918], [allcores] and ctest -j 4 in sequence.
Final N exit 0. Running ./build/win-msvc-debug/tests/vitrine_tests.exe "[msx]" to cover existing MSX1 and new machines.
[msx] exit 0, 19 cases / 18105 assertions. Running [v9938] then [tms9918] to check both VDP families.
[v9938] 0, 9 cases / 81 assertions. [tms9918] 0, 11 cases / 73 assertions. Running [allcores] to check service and registry compatibility.
[allcores] 0, 1 case / 1081 assertions. Running & 'C:\Program Files\CMake\bin\ctest.exe' --test-dir build/win-msvc-debug -j 4 for full regressions.

- [x] Full CTest exit 0 in 2885.59 s. 1174 registered, 1173 passed, 1 skipped (FFmpeg/x264 odd-sized frame). No failures.
- Final checkpoint. Phases 1?5 and 7?8 implemented with the limitations in docs/msx.md section 12. Optional 6 remains unchecked. Follow-up priorities are F-1 Spirit opening disk, Aleste DSK on WX, hardware timing and missing peripherals. Local manufacturer files remain in the read-only systemroms tree. No commercial ROMs added to the worktree.
