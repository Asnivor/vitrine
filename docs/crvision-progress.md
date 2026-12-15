# CreatiVision work log

**Resume note, 15 December.** The last CLI Lua diagnostic (hook.lua) is stalled after over 40 minutes.
Do not start another command while it runs. User asked for serial execution and PID-only stopping.
Awaiting permission for a PID lookup. Earlier checks passed 167 assertions in [crvision].
The later 14-sector change builds for CLI and DIR works on the original (empty catalogue).
Updated docs/crvision.md for the 14-sector layout and blank catalogue. No shell command
has been started since hook.lua. Still waiting after over 80 minutes. The running session
identifier 5338 is not a PID. Do not rerun hook.lua. Once the process exits, run the
ordered suite starting with ninja-wt.cmd crvision vitrine_tests, verify the Apple disk tests
too, run CTest, then verify the absolute scratch path and remove cv-dumps only.

1. [x] Review local references, shared components, ROM hashes and media.
2. [x] Implement models, cartridge decoding, bus, PIA, CPU, video, audio and state.
3. [x] Wire controllers, keyboards, launcher and debug services. Build and test BASIC.
4. [x] Exercise software, implement cassette playback and recording, verify round trips.
5. [ ] Verify models, pictures, audio, replay and shared tests. Document limitations. Consider floppy last.

Expected files include src/cores/crvision/{crvision.h,crvision.cpp,tests/crvision.cpp}, src/cores/{CMakeLists.txt,registry.cpp},
tests/CMakeLists.txt, src/frontend/{ui,app}.cpp, ui/theme.rcss, docs/{README,crvision,crvision-progress}.md,
THIRD-PARTY-NOTICES.md and licences under licenses/.

- [x] Read project guidance and code style. Next inspect local MAME and Vitrine sources. No code or builds yet.
- [x] sha1sum.exe tests/data/local/firmware/crvision/* returned 0, all five match MAME. No local WAV/CSW. BASIC is split in MAME and flat in TOSEC. Use the shared tape deck with a motor-gated clock.
- [x] Added crvision.h factory declaration. Next implement the bus and cartridge decoder. No build yet.
- [x] Recorded both MAME origins and BSD terms. Next cartridge.cpp. Check ROM order against split dumps.
- [x] cartridge.h/.cpp implement MAME 4-18K layouts and flat 32K. basico1 parts match TOSEC byte for byte. Laser disk.rom is 7680 bytes, outside MAME boards. Next keyboard, no build yet.
- [x] keyboard.h/.cpp implement two layouts, joysticks and bindings. Laser legends follow Manager, verify by typing. Next crvision.cpp, still unregistered.
- [x] Drafted CPU, PIA, video and sound in memory. Next integrate media, state and debug APIs in crvision.cpp, then register and build.
- [x] crvision.cpp complete for initial compile including state, debug and tape services. Next register in CMake with smoke tests.
- [x] Registered factory, CMake targets, TV bezel, keyboard styles and initial BASIC/replay tests. About to run ninja-wt.cmd crvision vitrine_tests for first compiler feedback.
- [x] First tests build exited 1 (keyboard button index narrowing). Changed indices to size_t and cleaned warnings. Rebuilding vitrine_tests then running [crvision].
- [x] ninja-wt.cmd crvision vitrine_tests exited 0. First [crvision] run next to check all nine replays and type PRINT.
- [x] vitrine_tests [crvision] exited 1, 40/41 assertions. All nine replay, Laser and Manager print 42, console name table non-ASCII or blank. Next run shared tags, allcores and CLI build for pictures.
- [x] Shared tests [tms9918],[sn76489] 17 cases, [m6502],[mc6821] 13 cases, both exit 0. Running [allcores] now to check core services.
- [x] [allcores] passed 2068 assertions exit 0. Building vitrine_cli to inspect the default display, then dump 300 frames into cv-dumps.
- [x] vitrine_cli linked exit 0. Dumping default console now for colour, border and WAV checks.
- [x] CLI default 300 frame dump exit 0, no duplicated or dropped frames. Inspecting PNGs now.
- [x] Viewed default PNG at 300, white with no cartridge. Staged concatenated MAME cartridges under cv-dumps. Next dump basico1 and Laser for comparison.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 150 --firmware-dir tests/data/local/firmware --dump cv-dumps/basic.png --media 0=cv-dumps/basico1.bin for visual verification.
- [x] basic dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 150 --firmware-dir tests/data/local/firmware --dump cv-dumps/laser.png --sync model=laser2001 for visual verification.
- [x] laser dump exit 0. Next inspect final frame.
- [x] Viewed green-on-black CreatiVision BASIC (1983) and Laser BASIC 1.0 prompts. Default WAV 5.981 s at hardware rate. Running Lua PRINT and VRAM inspection to decode console glyphs.
- [x] CLI Lua PRINT exit 0, viewed 42. VRAM $1000 codes $D4 $D2 are digits, fixed test decoding. Preparing round-trip tests, checking deck API.
- [x] Added CSAVE/CLOAD fresh-machine CSW tests. Rebuilding vitrine_tests and running [crvision] to check both ROM loaders.
- [x] vitrine_tests build exit 0. Running [crvision] with live save/load and BASIC checks now.
- [x] [crvision] exit 1, 78/79. Console CSAVE then CLOAD and RUN works, all PRINT checks pass. Laser CSW 16783 bytes stalls at LOADING PROGRAM. Investigate CA1 polling and tape length.
- [x] Laser $E834 generates low interval, $F108 measures falling to rising. Testing positive polarity to remove inter-byte overhead. Building vitrine_tests then [cvtape].
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to compile the latest change.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0. ts\CMakeFiles\vitrine_tests.dir\__\src\cores\crvision\tests\crvision_tests.cpp.obj
 [4/4] Linking CXX executable tests\vitrine_tests.exe
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to verify [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 1. test cases:  1 |  0 passed | 1 failed
 assertions: 38 | 37 passed | 1 failed
- [x] Positive polarity also stalled. Added temporary test hook to inspect Laser sync bytes and pulse threshold in [cvtape].
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to compile the latest change.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0. ts\CMakeFiles\vitrine_tests.dir\__\src\cores\crvision\tests\crvision_tests.cpp.obj
 [2/2] Linking CXX executable tests\vitrine_tests.exe
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to verify [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 1. test cases:  1 |  0 passed | 1 failed
 assertions: 34 | 33 passed | 1 failed
- [x] Trace found first header byte $2C instead of $A5. Laser $F07E waits for a long-short-long transition. Restoring MAME inversion, rerun Laser alone.
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to compile the latest change.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0. ts\CMakeFiles\vitrine_tests.dir\__\src\cores\crvision\tests\crvision_tests.cpp.obj
 [4/4] Linking CXX executable tests\vitrine_tests.exe
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to verify [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 1. test cases: 1 | 1 failed
 assertions: 6 | 5 passed | 1 failed
- [x] Both polarities detect $2C. Tracing transitions around the 4096th pilot cycle to see whether the Laser comparator armed before the marker.
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to compile the latest change.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0. ts\CMakeFiles\vitrine_tests.dir\__\src\cores\crvision\tests\crvision_tests.cpp.obj
 [2/2] Linking CXX executable tests\vitrine_tests.exe
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to verify [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 1. test cases: 1 | 1 failed
 assertions: 6 | 5 passed | 1 failed
- [x] Laser missed long-to-short transition at leader, $F07E. The deck initially assumes low even when CA2 idle high. Set initial levels explicitly before record and play, repeat trace.
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to compile the latest change.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0. ts\CMakeFiles\vitrine_tests.dir\__\src\cores\crvision\tests\crvision_tests.cpp.obj
 [4/4] Linking CXX executable tests\vitrine_tests.exe
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to verify [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 1. test cases: 1 | 1 failed
 assertions: 6 | 5 passed | 1 failed
- [x] Baseline Y=21 immediately after printing LOADING, then 29 (increase, not decrease). Trying transport keys immediately before Return as on a real recorder.
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to compile the latest change.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0. ts\CMakeFiles\vitrine_tests.dir\__\src\cores\crvision\tests\crvision_tests.cpp.obj
 [2/2] Linking CXX executable tests\vitrine_tests.exe
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to verify [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 1. test cases: 1 | 1 failed
 assertions: 6 | 5 passed | 1 failed
- [x] Laser pilot measured 21 again. Testing +5% cassette speed to vary the phase after the ROM prints LOADING. Temporary scale in add(), replace with a setting or remove.
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to compile the latest change.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0. [2/3] Linking CXX static library src\cores\vitrine_crvision.lib
 [3/3] Linking CXX executable tests\vitrine_tests.exe
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to verify [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 1. test cases: 1 | 1 failed
 assertions: 6 | 5 passed | 1 failed
- [x] At +5% Y=2. Trying -5% for phase during LOADING.
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to compile the latest change.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0. [2/3] Linking CXX static library src\cores\vitrine_crvision.lib
 [3/3] Linking CXX executable tests\vitrine_tests.exe
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to verify [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 1. test cases: 1 | 1 failed
 assertions: 6 | 5 passed | 1 failed
- [x] At -5% Y=29. Testing +7% to move the first measured edge just past a half period.
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to compile the latest change.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0. [2/3] Linking CXX static library src\cores\vitrine_crvision.lib
 [3/3] Linking CXX executable tests\vitrine_tests.exe
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to verify [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 0. ===============================================================================
 All tests passed (6 assertions in 1 test case)
- [x] Laser +7% playback passed, verified sync bytes A5 99 5A and output 42. Implement a playback speed sync setting for this ROM sensitivity and remove temporary instrumentation. Check console loops next.
- [x] Replaced temporary scaling with fractional transport clock and tape_speed setting. Added poll-loop acceleration and removed diagnostic hooks. Compare both speeds on both systems with [cvtape].
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to compile the latest change.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0. [3/4] Linking CXX static library src\cores\vitrine_crvision.lib
 [4/4] Linking CXX executable tests\vitrine_tests.exe
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to verify [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 1. test cases:  1 |  0 passed | 1 failed
 assertions: 55 | 53 passed | 2 failed
- [x] Both Laser loads passed at automatic speed. Console failed with shortened timing. Restoring console CSAVE window and adding MAME split image support.
- [x] Added parent ROM merge for MAME archives and TOSEC Chopper byte order. Check signature before building and rerun [cvtape].
- [x] Replaced provisional Chopper header heuristic with exact TOSEC digest matches. Rebuilding and verifying both cassette modes.
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to compile the latest change.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0. ts\CMakeFiles\vitrine_tests.dir\__\src\cores\crvision\tests\crvision_tests.cpp.obj
 [5/5] Linking CXX executable tests\vitrine_tests.exe
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to verify [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 0. ===============================================================================
 All tests passed (55 assertions in 1 test case)
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_cli to exercise ZIP insertion, models and game screens.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_cli exit 0. ninja: Entering directory `build/win-msvc-debug'
 [1/1] Linking CXX executable src\cli\vitrine-cli.exe
- [x] Cassette real-time and accelerated tests passed 55 assertions. Staged 15 unmodified TOSEC games in cv-dumps. Next run CLI serially and inspect screenshots.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 100 --firmware-dir tests/data/local/firmware --dump cv-dumps/crvision.png --sync model=crvision --media 0=tests/data/local/crvision/mame-sl/crvision/crvision/basico1.zip for visual verification.
- [x] crvision dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 100 --firmware-dir tests/data/local/firmware --dump cv-dumps/japan.png --sync model=japan --media 0=tests/data/local/crvision/mame-sl/crvision/crvision/basico1.zip for visual verification.
- [x] japan dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 100 --firmware-dir tests/data/local/firmware --dump cv-dumps/funvision.png --sync model=funvision --media 0=tests/data/local/crvision/mame-sl/crvision/crvision/basico1.zip for visual verification.
- [x] funvision dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 100 --firmware-dir tests/data/local/firmware --dump cv-dumps/wizzard.png --sync model=wizzard --media 0=tests/data/local/crvision/mame-sl/crvision/crvision/basico1.zip for visual verification.
- [x] wizzard dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 100 --firmware-dir tests/data/local/firmware --dump cv-dumps/rameses.png --sync model=rameses --media 0=tests/data/local/crvision/mame-sl/crvision/crvision/basico1.zip for visual verification.
- [x] rameses dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 100 --firmware-dir tests/data/local/firmware --dump cv-dumps/vz2000.png --sync model=vz2000 --media 0=tests/data/local/crvision/mame-sl/crvision/crvision/basico1.zip for visual verification.
- [x] vz2000 dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 100 --firmware-dir tests/data/local/firmware --dump cv-dumps/mk2.png --sync model=mk2 --media 0=tests/data/local/crvision/mame-sl/crvision/crvision/basico1.zip for visual verification.
- [x] mk2 dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 100 --firmware-dir tests/data/local/firmware --dump cv-dumps/manager.png --sync model=manager for visual verification.
- [x] manager dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/Air.png --media 0=cv-dumps/Air.bin for visual verification.
- [x] Air dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/Astro.png --media 0=cv-dumps/Astro.bin for visual verification.
- [x] Astro dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/Auto.png --media 0=cv-dumps/Auto.bin for visual verification.
- [x] Auto dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/chopper.png --media 0=cv-dumps/chopper.bin for visual verification.
- [x] chopper dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/Crazy.png --media 0=cv-dumps/Crazy.bin for visual verification.
- [x] Crazy dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/Deep.png --media 0=cv-dumps/Deep.bin for visual verification.
- [x] Deep dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/hapmon.png --media 0=cv-dumps/hapmon.bin for visual verification.
- [x] hapmon dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/Locomotive.png --media 0=cv-dumps/Locomotive.bin for visual verification.
- [x] Locomotive dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/Mouse.png --media 0=cv-dumps/Mouse.bin for visual verification.
- [x] Mouse dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/Planet.png --media 0=cv-dumps/Planet.bin for visual verification.
- [x] Planet dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/Police.png --media 0=cv-dumps/Police.bin for visual verification.
- [x] Police dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/soccer.png --media 0=cv-dumps/soccer.bin for visual verification.
- [x] soccer dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/Sonic.png --media 0=cv-dumps/Sonic.bin for visual verification.
- [x] Sonic dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/Tank.png --media 0=cv-dumps/Tank.bin for visual verification.
- [x] Tank dump exit 0. Next inspect final frame.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 120 --firmware-dir tests/data/local/firmware --dump cv-dumps/tennis.png --media 0=cv-dumps/tennis.bin for visual verification.
- [x] tennis dump exit 0. Next inspect final frame.
- [x] Viewed prompts for all nine models, and 15 TOSEC carts at frame 120. Thirteen distinct colour game screens plus Hapmon, Soccer still black. Native PNG rows are doubled. Check sound and Soccer later in boot.
- [x] Running ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --frames 600 --firmware-dir tests/data/local/firmware --dump cv-dumps/soccerlate.png --media 0=tests/data/local/crvision/mame-sl/crvision/crvision/soccer.zip for visual verification.
- [x] soccerlate dump exit 0. Next inspect final frame.
- [x] Viewed MAME soccer.zip at frame 600, World Cup field visible. Checking WAV header and Laser disk interface addresses.
- [x] 600-frame MAME Soccer WAV 574174 stereo frames at 48000 Hz = 11.962 s, peak 16749. Retain MAME crystal. Laser $C0A1 checks $1200=A2, JMP ($2FFE). disk.rom accesses Disk II switches $1120-2F, $1140 protect. Implement via shared Disk2 with half-rate clock. Only local disk kaarme.zip.
- [x] Added disk ROM overlay and Disk2 media, state and activity services in crvision.cpp. First build CLI to inspect Laser DOS boot with kaarme.zip. Sector order unconfirmed.
- [x] Resumed 15 December. ninja-wt.cmd crvision vitrine_cli exit 0. Next boot Laser with disk.zip and kaarme.zip.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=tests/data/local/crvision/mame-sl/laser2001_flop/laser2001_flop/kaarme.zip --frames 300 --dump cv-dumps/dos.png to check Laser disk startup.
- [x] ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=tests/data/local/crvision/mame-sl/laser2001_flop/laser2001_flop/kaarme.zip --frames 300 --dump cv-dumps/dos.png exit 0.
- [x] Viewed DOS frame 300. BASIC banner, no cursor. Check PC and drive activity over longer boot, try DIR.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=tests/data/local/crvision/mame-sl/laser2001_flop/laser2001_flop/kaarme.zip --script cv-dumps/dos.lua --dump cv-dumps/ld.png to diagnose DOS boot and DIR.
- [x] ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=tests/data/local/crvision/mame-sl/laser2001_flop/laser2001_flop/kaarme.zip --script cv-dumps/dos.lua --dump cv-dumps/ld.png exit 0.
- [x] PC loops $137A, X=$60. Indexed Disk II port $112C,X reaches $118C. Check address aliases before repeating.
- [x] Mapped indexed $1180 and base $1120 aliases used by disk.rom. Rebuilding CLI to recheck DIR.
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_cli to check indexed disk ports.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_cli exit 0.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=tests/data/local/crvision/mame-sl/laser2001_flop/laser2001_flop/kaarme.zip --script cv-dumps/dos.lua --dump cv-dumps/ld.png to inspect DIR after the port fix.
- [x] ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=tests/data/local/crvision/mame-sl/laser2001_flop/laser2001_flop/kaarme.zip --script cv-dumps/dos.lua --dump cv-dumps/ld.png exit 0.
- [x] Viewed Laser DOS V1.0 banner and DIR. Command responds DISK I/O ERROR, no disk game yet. Prioritising cassette regression before further disk work.
- [x] Strengthened CSW tests to verify transport state, file format, LIST of the loaded program and RUN on fresh machines. Next build and run [cvtape].
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to build core and tests.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0.
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to check [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 1.
- [x] CSAVE/CLOAD/LIST/RUN executed in all four cases. Three assertions failed due to spaces in Laser LIST and cursor blinking. Inspecting tokenised program locations to compare actual memory.
- [x] Probed VRAM and RAM with CLI Lua scripts, exit 0. Comparing 15 console VRAM bytes at $1C00 or 9 Laser bus bytes at $5001 to the original, and checking LIST and RUN separately.
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to build core and tests.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0.
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" to check [cvtape].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[cvtape]" exit 0.
- [x] [cvtape] passed 79 assertions, including loaded memory identical to CSAVE source. No TOSEC cassette, so running original BASIC quiz via CSAVE, NEW, CLOAD, RUN for visual check.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --script cv-dumps/game.lua --dump cv-dumps/quiz.png to verify a BASIC game from tape.
- [x] ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --script cv-dumps/game.lua --dump cv-dumps/quiz.png exit 0.
- [x] Viewed quiz loaded from tape. Shift+0 types @ on Laser, causing a syntax error in line 30. Check ROM legend tables and retry.
- [x] Laser ROM $E8A3 key table uses Y1 bit 3 for minus/equal and Y3 bit 2 for semicolon/plus. Manager differs. Retrying quiz with correct contact, then update OSK.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --script cv-dumps/game.lua --dump cv-dumps/quiz.png to check corrected tape quiz.
- [x] ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --script cv-dumps/game.lua --dump cv-dumps/quiz.png exit 0.
- [x] Viewed tape quiz after NEW/CLOAD/RUN. Answer 42 produced YOU WIN. Cassette checks complete. Next apply keyboard ROM table findings and verify sound and replay.
- [x] Corrected Laser and Manager punctuation and paired arrows using translation tables. Next verify all model prompts and a sounding game with active replay.
- [x] Switched tests to host archive handling, all nine prompts, byte-for-byte state reload, TOSEC Sonic Invader audio count and replay with joystick input, plus seven board sizes. Build and [crvision] next.
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests to build core and tests.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_tests exit 0.
- [x] Starting ./build/win-msvc-debug/tests/vitrine_tests.exe "[crvision]" to check [crvision].
- [x] ./build/win-msvc-debug/tests/vitrine_tests.exe "[crvision]" exit 0.
- [x] All 167 assertions in 5 [crvision] tests passed. Verified game audio, replay and all prompts. Next write docs and audit notices.
- [x] Added docs/crvision.md, core README and index entries. Checked both notice rows and BSD files. Next revisit Laser disk reads, then final ordered regression run.
- [x] Disk investigation. $136B reads standard D5 AA 96 address marks. Trace RAM $2C-$2F for decoded sectors and $4F2C for head steps.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=tests/data/local/crvision/mame-sl/laser2001_flop/laser2001_flop/kaarme.zip --script cv-dumps/trace.lua to check sector addresses.
- [x] ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=tests/data/local/crvision/mame-sl/laser2001_flop/laser2001_flop/kaarme.zip --script cv-dumps/trace.lua exit 0.
- [x] Trace shows valid GCR sector IDs. Laser format loop $17CD uses 40 tracks, $17F8 uses 14 sectors. Current Apple 35x16 layout reads game bytes as directory links.
- [x] kaarmepeli.img has an empty directory track (17), but track 19 sector index 4 contains a file map and sector 6 starts a linked BASIC program. ROM table $187C maps logical 13 and 12 to those sectors. Plan real 14-sector GCR and a non-destructive recovery check.
- [x] Added physical 14-sector order to shared apple_disk.cpp, including size-aware export and state restoration. Next rebuild CLI, inspect DIR on unmodified image.
- [x] Starting cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_cli to check GCR image changes.
- [x] cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd crvision vitrine_cli exit 0.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=tests/data/local/crvision/mame-sl/laser2001_flop/laser2001_flop/kaarme.zip --script cv-dumps/dos.lua --dump cv-dumps/ld.png to inspect unmodified disk with 14 sectors per track.
- [x] ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=tests/data/local/crvision/mame-sl/laser2001_flop/laser2001_flop/kaarme.zip --script cv-dumps/dos.lua --dump cv-dumps/ld.png exit 0.
- [x] Unaltered kaarme.zip now boots to Laser DOS and DIR returns normally with an empty listing, matching sector contents. Testing directory recovery only on a scratch copy.
- [x] Constructed scratch-only VTOC and KAARME directory entry referencing original sector chain. No changes to local media. CLI DIR and RUN next.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=cv-dumps/recover.img --script cv-dumps/recover.lua --dump cv-dumps/rec.png to check catalogue recovery and RUN.
- [x] ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=cv-dumps/recover.img --script cv-dumps/recover.lua --dump cv-dumps/rec.png exit 0.
- [x] Scratch DIR shows B KAARME. RUN KAARME returns FILE NOT EXIST. Check directory name padding and code page.
- [x] ROM $192D fills the name with $5E. Changed just the scratch directory record and rerunning.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=cv-dumps/recover.img --script cv-dumps/recover.lua --dump cv-dumps/rec.png to inspect DOS name padding.
- [x] ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=cv-dumps/recover.img --script cv-dumps/recover.lua --dump cv-dumps/rec.png exit 0.
- [x] RUN accepted after ASCII names padded with $5E. Checking loaded bytes and LIST for possible damage to the BASIC file.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=cv-dumps/recover.img --script cv-dumps/recover.lua --dump cv-dumps/rec.png to inspect game memory and LIST.
- [x] ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=cv-dumps/recover.img --script cv-dumps/recover.lua --dump cv-dumps/rec.png exit 0.
- [x] DOS RUN entered an empty prompt. BASIC $5001 remains zero. Inspect decoded data, addresses and DOS buffers after LOAD.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=cv-dumps/recover.img --script cv-dumps/check.lua --dump cv-dumps/rec.png to diagnose LOAD.
- [x] ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=cv-dumps/recover.img --script cv-dumps/check.lua --dump cv-dumps/rec.png exit 0.
- [x] DOS found $13/$0D and read the sector into $BA00. Checking file header and side effects on the high RAM buffers.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=cv-dumps/recover.img --script cv-dumps/check.lua to inspect high RAM buffers.
- [x] ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=cv-dumps/recover.img --script cv-dumps/check.lua exit 0.
- [x] Read $BA00 file map matches disk sectors. Trace DOS reads to find why the first program sector is skipped.
- [x] Starting ./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core crvision --firmware-dir tests/data/local/firmware --sync model=laser2001 --media 0=tests/data/local/crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip --media 2=cv-dumps/recover.img --script cv-dumps/hook.lua to trace Laser DOS LOAD.
