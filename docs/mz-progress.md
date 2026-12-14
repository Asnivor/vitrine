# Sharp MZ work log

1. [x] Study contracts and references, implement and test shared timer.
2. [x] Build MZ-700 and Japanese model with banks, raster, PPI, sound and debug services.
3. [x] Add MZ-80K and A, scrolling, keyboards and launcher integration.
4. [x] Verify typed monitor commands and deterministic replay.
5. [x] Implement cassette signals and acceleration, verify BASIC and games.
6. [x] Document, inspect dumps, measure audio and run full suite. Optional MZ-800 only afterwards.

Expected files are src/devices/io/i8253/ and src/cores/mz/ (including tests and README),
src/{devices,cores}/CMakeLists.txt, tests/CMakeLists.txt, src/cores/registry.cpp,
src/frontend/{app,ui}.cpp, ui/theme.rcss, docs/{README,mz,mz-progress}.md,
THIRD-PARTY-NOTICES.md and licenses/mame-mz*. No builds yet. Next inspect device APIs.
Use only the supplied Ninja wrapper, serial commands, no network or git writes.

Timer and timing tests written. About to build vitrine_tests with the supplied wrapper to check integration,
then run [i8253]. The timer counts falling edges for cascading. No MZ sources yet.

Checkpoint 1. cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd mz vitrine_tests exited 0
(despite vswhere warning). ./build/win-msvc-debug/tests/vitrine_tests.exe "[i8253]" exited 0, 8 cases / 17 assertions.
Next study the MZ memory decode and ROMs and reuse a neighbouring Z80 core's service plumbing.

Keyboard tables and attribution added, not yet in build. MAME JOY exposes only four active-high direction
bits. Current second stick and trigger mapping is provisional. MZ-700 service manual VRAM section specifies
WAIT until BLNK, and clock diagram gives 1.1084 MHz (crystal / 16) despite MAME configuring /20.
Implementing both machine families together because the PPI, timer and monitor entry points are shared.

Core registered with four models, CRT, timer, deck signal path, debugger and state. About to build
vitrine_tests for the first compile check. Pending machine tests, acceleration, OSK styling and validation.

Checkpoint 2. ninja-wt.cmd mz vitrine_tests exited 0, all four model paths compiled. No machine
test results yet. Next exercise the banks with a Z80 fixture and type L into the four real monitors.

Monitor disassembly shows the common loader in 1Z-013A/B (Japanese 1Z-009B), SP-1002 and SA-1510.
Added a hook at the mark search after the motor check, with the original XOR A and stack unwind.
About to rebuild vitrine_tests and run [mz] to check bank switching and typed L with save/replay.

ninja-wt.cmd mz vitrine_tests exited 0. vitrine_tests.exe "[mz]" exited 1 (12/13 assertions).
Banks passed. SP-1002 echoed L then prompted again, its table at &0196 requires LOAD. Other models
answered L and replayed. Corrected the test. About to rebuild and run [mz] including 1Z-013B,
PRINT 6*7, Ace Racer and Man-Hunt. Still need the real-time comparison.

ninja-wt.cmd mz vitrine_tests and vitrine_tests.exe "[mz]" exited 0 (2 passed, 2 skipped).
All four monitor and replay checks passed. TOSEC files are nested under their own stems. Fixed the paths,
added an eight-byte M12 test. Rebuilding and running [mz] including 23 seconds of normal-speed tape.

Build 0. [mz] exited 2. BASIC reached Ready, but simultaneous SHIFT and colon gave 6 then syntax
error. Man-Hunt name present (check title separately). The small tape showed LOADING T and empty payload
after 90 frames. Rebuild and rerun with SHIFT lead-in and more time for motor spin-up, capture PC and tape time.

Build 0. [mz] exited 1, 4/5 passed including real-time PWM versus accelerated M12. SHIFT lead-in
fixed PRINT 6*7 (42). Ace Racer remains at PLAY. About to rebuild and check [mzbasic] and [mzgame] with
PC, tape position and bank diagnostics. Tighten Man-Hunt to exclude a LOADING message.

Build 0. "[mzbasic],[mzgame]" exited 1. Man-Hunt reached title. At PLAY the PC was &0D3B
in RAM. 1Z-013B installs a separate loader there. Added a signature-guarded hook at &0A8B.
Rebuild and run [mzbasic] to verify the BASIC LOAD and RUN path.

Build 0, [mzbasic] -s exited 1. Corrected the hook by one byte (DI is &0A8B,
CALL NC is &0A8C). Rebuild and retest [mzbasic].

Build 0, [mzbasic] exited 1 because the test expected RACER after RUN. The actual screen
shows ACE RACER before RUN and two columns connected by a broad horizontal bar afterwards. Test both.
Added keyboard themes, bezel choices and corrected MZ-700 OSK positions from Owner's Manual p.117.
Manual p.14 specifies 895 kHz for CLK0, conflicting with PAL LOAD on p.5. BASIC's note divisor
&04EC for A at 880 Hz agrees with PAL /16. Next check all requested test filters in sequence.

Added gated tone tests and CSW write-back, formatted new C++ with Visual Studio clang-format.
About to build vitrine_tests and check [mz], [i8253], [ppi8255], [allcores] in order.

Checkpoint 3. ninja-wt.cmd mz vitrine_tests 0. vitrine_tests.exe "[mz]" 0 (6 cases / 37 assertions),
"[i8253]" 0 (8 / 17), "[ppi8255]" 1 (no tests matched), "[allcores]" 0 (1 / 1316).
Monitor, BASIC, games, real-time PWM, replay and audio tests pass. Next check PPI tag, build vitrine_cli
with the wrapper and dump monitor, BASIC and games in mz-scratch. Check WAV duration at actual raster rate.

Existing CPC cases use [ppi], 8 tests / 34 assertions passed (exit 0). ninja-wt.cmd mz vitrine_cli
exited 0. Starting the requested 300-frame CLI dump f.png in mz-scratch to inspect the PAL screen.

CLI 300-frame dump exited 0. PNG showed mirrored glyphs. CG byte &0029 confirmed both MZ-700
ROMs are LSB first, K/A are MSB first. Corrected bit order and centred border for CRT retrace.
Added a pixel regression and an actual [ppi8255] MZ row-strobe test. Rebuild then rerun ordered filters.

Build exited 0. [mz] 8/45, [i8253] 8/17, [ppi8255] 1/4 all exit 0 (cases/assertions).
Running [allcores] again for integration, then rebuilding the CLI to repeat picture checks.

"[allcores]" passed (1316 assertions), ninja-wt.cmd mz vitrine_cli exited 0. Repeating the 300-frame
monitor dump, then 600 frames to WAV, and Lua-driven software checks.

CLI dumps exited 0. Inspected f_000300.png, all four model prompts, BASIC Ready, Man-Hunt title and
Ace Racer (yellow background, black road with a chequered line). Glyph order, black borders and colours
look correct. The CRT doubles scanlines in PNGs, VideoView corrects to 4:3. 600-frame WAV at 48 kHz has
575581 stereo frames (11.991271 s versus 11.991292 s expected at 50.036 Hz). No dump failures.
Remaining work is to review input limitations, finish docs, delete mz-scratch and run full CTest.

Further hardware check. MZ-80K service manual p.8 shows an OUT0 frequency divider and direct
inverted OUT2 interrupt. Added the mono divider, removed dependence on PC2 for mono, added frequency
checks and accelerated M12 on all models. Added rate reload and trigger tests. Next build and retest.

Build 0. [i8253] 10 cases / 28 assertions passed. [mz] exited 1, 7/8 passed including buzzer
frequency. SA-1510 had read the header and was still in &0764 at 180 frames. Rebuild and run [mzpwm]
with a longer delay.

Build exited 0. [mzpwm] passed (9 assertions) with all four accelerated loads and one real-time
MZ-700 load. Checked all 84 .mzf files actually present under Games (brief estimated 98). Every declared
length matches the payload. Only Man-Hunt and Ace Racer have been exercised as games. Reviewing style
and preparing the final serial verification including CTest.

Named the tape entry points, grouped the keyboard matrices by strobe and added a wraparound
pixel test for SA-1510. Starting the final ordered build and test run to check the latest audio and display changes.

Build 0 with C4267 at the BASIC return address. Made the conversion explicit. Rebuilding vitrine_tests.

Final vitrine_tests build 0, no compiler warnings. [mz] 9/57, [i8253] 10/28, [ppi8255] 1/4,
all exit 0. Next [allcores], CLI rebuild and dump, then full suite.

Final [allcores] 1/1316 and CLI build exited 0. Redumping 300 frames on default model to verify
the rebuilt CLI before closing out the scratch directory.

Final 300-frame CLI dump exited 0, inspected correct monitor. The recursive cleanup command was
blocked by policy. Removed only named scratch outputs and the empty directory with PowerShell (0).
Wrote docs/mz.md, docs index and core README. About to run & 'C:\Program Files\CMake\bin\ctest.exe' --test-dir build/win-msvc-debug -j 4 for the full regression check.
No other command will run until it finishes.

Final checkpoint. CTest exited 0 in 2730.30 seconds, 1271 registered, 1270 passed and one unrelated
ffmpeg x264 case skipped. All six main phases are checked. The optional MZ-800 was not implemented.
Remaining accuracy work is independent MZ-1X03 signalling (currently shared digital direction bits
and provisional triggers), Japanese video timing, precise blanking and physical WAV/CSW validation.
No scratch data left. No commits, network, branch changes or edits to third-party code.
