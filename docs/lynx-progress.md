# Camputers Lynx worker's progress log (2026-12-14)

One line per checkpoint: what was done, the command, its result, what came next. Written so the work can be
picked up.

1. **Read the briefs and references.** `cat BRIEF-round3-common.md`, `CLAUDE.md`, `docs/code-style.md`,
   MAME's `camplynx.cpp`/`camplynx_cas.cpp`/`camplynx_dsk.cpp`, the reviews' photographs, the ROM dumps.
   Found the CRTC register tables in the ROMs and read them (48K: R0=47, R1=32, R4=77, R5=2, R6=63, R7=68,
   R9=3; 128K: R0=95, R1=64, R4=70, R5=28, R6=63, R9=3) and the loader loops' code.
2. **Wrote the core skeleton**: `src/cores/lynx/{lynx.h,lynx.cpp,keyboard.h,keyboard.cpp,tap.h,tap.cpp,
   disk.h,disk.cpp}`; registered in `src/cores/CMakeLists.txt`, `src/cores/registry.cpp` and
   `tests/CMakeLists.txt`.
   `./scripts/build.ps1 -NoTest -Target vitrine_lynx` -> built (after fixing the wd1793 include path).
3. **First boot.** `vitrine-cli run --core lynx --frames 300 --firmware-dir tests/data/local/firmware
   --dump scratch/f48/f.png` -> an assertion (`std::array` out of range): the keyboard table's bit **masks**
   were used as **indices**. Fixed to bit numbers. Then the boot screen showed only fragments.
4. **Video debugging.** Dumped the RAM per frame (`VITRINE_LYNX_DUMP_RAM`) and found the plane layout:
   the logo in the red plane at rows 10..25 with a 32-byte line. Fixed `draw_character` to address
   `(row_start_ma << 2) + (ra << 5) + c0`. Then found the VideoView **pitch** was the visible width rather
   than the buffer stride, doubling the picture's rows. Fixed; the 48K, 96K and 128K boot screens render.
5. **The interrupt.** One per VSYNC, latched until the CPU acknowledges (`IRQACKCallback`), so the ROM's
   handler does not re-enter itself.
6. **Tests.** `src/cores/lynx/tests/lynx_tests.cpp`: models boot; `PRINT 6*7` on every model; determinism
   and savestate replay; state round-trip; banking; tape; disks; audio length. Build:
   `./scripts/build.ps1 -NoTest -Target vitrine_tests`; run: `vitrine_tests.exe "[lynx]"` -> all pass.
7. **The tape did not load.** Traced the ROM's loader with `ExecHooks` step hooks: the A5 sync was found,
   the byte after it read 0x00 instead of 0x22. Two bugs: the `.tap` reader never emitted the program-name
   header into the signal (fixed in `tap.cpp`), and the acceleration advanced the CPU clock as well as the
   tape, advancing it twice on the next read (fixed: `deck_.advance` skips the tape without spending
   emulated time, as MSX's does).
8. **Tapes load.** `LOAD"6845P"`, then 3D Monster Craze (`MLOAD"3D MONSTER"`, a title screen in red, blue
   and green) and Air Raid (`LOAD"AIR RAID"`). The accelerated and real-time loads of 6845p agree over the
   program's memory (BASIC's workspace and the stack differ only in the load's timing counter).
9. **Disks.** `.ldf` 40/80/160-track geometries; the FD1793's drive select latch: the motor line is active
   low (MAME's `mon_w`), which was inverted -> "DOS error &C0 Not ready". After the fix `EXT DIR`/`EXT D.`
   lists the Lynx Revival disk and `EXT BOOT` boots CP/M 2.2 on the 128K.
10. **Sound.** 600 frames dump 12.05 s at 48 kHz with the boot beep (peak 17736).
11. **UI and paperwork.** `kKeySizes` "lynx", `.osk.lynx` in `ui/theme.rcss`, the bezel in `app.cpp`,
    `docs/lynx.md`, this log, the README index, THIRD-PARTY-NOTICES and
    `licenses/MAME-camplynx-BSD-3-Clause.txt`.

## What is next

- The 128K's `TAPE n` speeds as a sync setting (a 48K tape on a 128K).
- A composite/TV display option, as the other cores have.
- Smoke-test the Scorpion and Danish extension ROMs' extra commands.
- The full suite (`ctest -j 3`) and a release build if time allows.

## Final checkpoints

12. **The 128K's tape loader.** The 128K's loader is at &0D76 with its vector at &62A3, its wait loop at
    &0D7C (61 cycles) and its count loop at &0D89 (35). A trace showed the name bytes read correctly but
    the file not loaded: the tape's name is `Graphic128` and the test typed `GRAPHIC128` (the name
    comparison is case-sensitive). With `6845P` the 128K loads (the program's text appears in RAM), and the
    tape test now covers both the 48K's and the 128K's loader.
13. **EXT LOAD/EXT MLOAD.** `EXT LOAD "name"` on a code file gives "DOS error &F1 File type";
    `EXT MLOAD "SCROLL"` loads and the RAM changes. Added to the disk test.
14. **Final test run.** `vitrine_tests.exe "[lynx]"` -> all pass (231 assertions in 10 test cases);
    `vitrine_tests.exe "[lynx],[osk],[allcores],[firmware]"` -> all pass (4161 assertions in 14 test
    cases). The whole suite (`ctest -j 3`) was started but takes about two hours on
    this shared machine; it was stopped after test 113 with no failures among the 110 that had run.
15. **The GUI.** `vitrine --core lynx --capture ...` with `paths/firmware` set in the config: the TV
    bezel and the `.osk.lynx` keyboard (its first legend layout overlapped the shifted symbols; moved the
    main legend down and the keyword below the key).
