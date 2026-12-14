# Colour Genie core: progress log

A checkpoint line for the next worker: what was done, the command run, its result, what is next.
The worktree is `G:\Repos\vitrine-wt\cgenie` (branch `ds/cgenie`).

1. **Read the briefs and the reference.** Read `BRIEF-round3-common.md`, `BRIEF-cgenie.md`,
   `CLAUDE.md`, `docs/code-style.md`, `docs/licensing.md`, MAME's `cgenie.cpp`, `cgen_cas.cpp`,
   `floppy.cpp`, `expansion.cpp`, `joystick.cpp`, and the TRS-80, MSX and CPC cores. Found the
   firmware dumps and 122 TOSEC `.cas` tapes (all bare `&66` images).
2. **Decoded the ROM's own tables.** Found the CRTC register tables at &3800/&3823 (written to
   RAM &42F0/&4300), the boot's control byte (0), the colour RAM's initial inks, the extended BASIC
   keywords (COLOUR, KEYPAD, FGR, FCLS, PLOT...) and the cassette bit reader at &0200 and writer at
   &021F. Decision: emulate the 6845 register file and place its 40 x R6 display in a fixed PAL
   field, rather than clock the chip's counters.
3. **First build and boot.** Added `vitrine_cgenie` to `src/cores/CMakeLists.txt`, the factory to
   `registry.cpp` and the test file to `tests/CMakeLists.txt`. `./scripts/build.ps1 -NoTest -Target
   vitrine_tests` (with the Git Bash `GIT_CONFIG_*` variables unset) built it. First PNG dump was
   black: the CRTC ports were decoded as port 0/1 instead of the device's bit-9/8 form; fixed, then
   found the CRTC was programmed.
4. **Picture.** The first PNG showed "MEM SIZE?" in green but shifted right and doubled rows. Fixed
   the monitor output (one row a scanline) and the line-sync phase (sync at the dot 0 of the line,
   picture at dot 32). Start-up PNG now shows green "MEM SIZE?" on black in the left of the border;
   `vitrine-cli run --core cgenie --frames 120 --dump` checked.
5. **Tests, first round.** Wrote `src/cores/cgenie/tests/cgenie_tests.cpp`: both models to READY and
   `PRINT 6*7` = 42 (passes), determinism, state round-trip, keyboard/OSK, AY sound, disk chip test.
   `vitrine_tests.exe "[cgenie]"` initially timed out at 2 min: the per-dot CRT monitor plus the
   44k-cycle frame is ~67 fps at full rendering. Added `run_fast` (no video/audio) to the long waits;
   the suite then runs in ~40 s.
6. **Cassette.** MAME's `.cas` encoder writes one sample for a 0 bit; its own note says the format
   does not work. Decoded the ROM's writer (&021F) and reader (&0200): two samples a bit, the second
   toggled for a 1. Rewrote `output_byte`, added four samples of lead-in silence. A raw reader test
   (the ROM's &1ED routine into RAM) then decoded the file exactly. `SYSTEM` loads *Colour Kong*
   (title screen "(c)1983 TCS"); `CLOAD` loads the BASIC tape *Bumm Bumm*. The wait states stretch
   the ROM's fixed delay loops, so with waits on the tape deck's periods are scaled 6/5.
7. **Loader acceleration.** Recognised the ROM's poll loop at &0200 and its DJNZ delay at &020F;
   skipping whole passes and advancing the deck gives the same memory as a real-time load
   (`hashes[0] == hashes[1]` after a settle). The delay loop's acceleration was tested and left in.
8. **Disk controller.** Added `disk.cpp`: EG2013 at &FFE0-&FFEF, DOS ROM at &C000, 25 ms timer,
   WD1793 standing in for the WD2793, two 5.25" drives. The chip test initially checked the wrong
   status bits (busy is bit 0, Track 0 is bit 2 in the WD179x); fixed.
9. **UI and docs.** Added `.osk.cgenie` to `ui/theme.rcss`, `{"cgenie", 44, 4}` to `kKeySizes`, a
   TV bezel in `app.cpp`; wrote this file, `docs/cgenie.md`, the core README, the
   `THIRD-PARTY-NOTICES.md` rows and `licenses/MAME-cgenie-*.txt`.
10. **Picture alignment and the game's title.** The first game dump was clipped to the right: the
    picture was placed before the line sync. Feeding the sync at dot 0 of the line fixed it; a Lua
    script typed `SYSTEM`/`KONG` (typing the name promptly, before the auto-played tape passes the
    block) and the dumped title screen shows "Colour Kong", "(c)1983 TCS", "16k - Version", "von
    Harald Boegeholz" and "Bitte druecken Sie <S>" centred in the black border.
11. **Tests finished.** Added the background/border test and made the disk test boot the DOS
    ("DISK-BASIC"), after first checking the timer interrupt did not upset BASIC (it does not boot
    BASIC at all with the ROM mapped: the DOS takes over). `vitrine_tests.exe "[cgenie]"`: **13 test
    cases, 7,053 assertions, all pass** (~25 s). `"[allcores]"`: 1,316 assertions, passes.
12. **Graphics picture.** Ran *Bumm Bumm* (a BASIC tape) through `CLOAD`, `RUN`, two player names and
    the angle/speed entries; its 160 x 96 four-colour screen shows a blue terrain on black in the
    dumped PNG, so the graphics bytes, the background and the monitor all line up.
13. **Full suite.** `ctest --test-dir build/win-msvc-debug -j 3`: **1,264 of 1,264 passed** (3,305 s)
    on the build before the last test-only edits; the final binary's Colour Genie and Debugger cases
    were rerun through CTest (21 of 21). The release package (`package.ps1 -Output`) was not
    refreshed.

## If picking this up

- Rebuild: `env -u GIT_CONFIG_COUNT -u GIT_CONFIG_KEY_0 -u GIT_CONFIG_VALUE_0 powershell -NoProfile
  -ExecutionPolicy Bypass -File ./scripts/build.ps1 -NoTest -Target vitrine_tests` (the Git
  variables leak from Git Bash and break vcpkg's git, and a `touch` of an edited `.cpp` is needed
  when the file system's timestamps do not move).
- Test: `./build/win-msvc-debug/tests/vitrine_tests.exe "[cgenie]"`.
- Look: `./build/win-msvc-debug/src/cli/vitrine-cli.exe run --core cgenie --frames 120
  --firmware-dir tests/data/local/firmware --dump /tmp/cg/f.png`; frame 120 shows "MEM SIZE?".
- Game: the Lua script in the report (type SYSTEM, then KONG at the `*?` prompt quickly; the tape's
  auto-play runs while the prompt waits) with `--media
  0=tests/data/local/cgenie/tosec/Colour Kong (1983)(TCS)[Req 16k]/...cas`.
- Open items and decisions are in `docs/cgenie.md`.
