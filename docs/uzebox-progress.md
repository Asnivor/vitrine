<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Uzebox progress

1. [x] Study docs, adjacent cores and local references. Check notice requirements.
2. [x] ATmega644 decoder, execution, peripherals, disassembler and tests in src/devices/cpu/avr8, src/devices/CMakeLists.txt, tests/CMakeLists.txt, licenses and THIRD-PARTY-NOTICES.md.
3. [x] Board, slots, services, states and tests in src/cores/uzebox. Register in cores CMake and registry, frontend monitors, shelf recognition, media formats and tests/media/starts.txt.
4. [x] Original ROM and pins in tests/roms/uzebox. Build vitrine_tests and run avr8, uzebox, allcores, media and starts sequentially, then build vitrine_cli.
5. [x] Check pictures, pads, sound, storage, replay and throughput with local games. Write docs/uzebox.md, update both README indexes and docs/machine-checklist.md. Card left for main session.

Fresh start on cx/uzebox. Read CLAUDE.md, common brief and style. Task-specific sequential ninja-wt commands supersede common build instructions. No edits yet beyond this log.

- [x] 1. Reviewed machine contract, services, licensing, adjacent patterns, test harness and uzem timing. Use shared Intel HEX, SdCard and ImageFileSlot. test-rom only supplies firmware, so use a private test provider key, no firmware requirement. Use 1440 clock samples, PB0 rising edges, 168-clock porch like uzem. Plan a shared opcode table (immutable across state restore) and lazy timer events. No build yet.

2 in progress. Added opcode table, disassembly, AVR, event timers and peripheral registers plus tests and MIT notice. About to run cmd /c G:/Repos/vitrine-wt/tools/newcores/ninja-wt.cmd cx-uzebox vitrine_tests then list-tags and [avr8]. Board not yet started.

- [x] 2. First vitrine_tests build exit 0 (vswhere warning harmless), --list-tags confirmed requested tags, vitrine_tests.exe "[avr8]" exit 0, 837 assertions in 5 cases. More coverage planned. Next board, registration, ROM. No real games checked yet.

- [x] 3. Board and slots, services, registration and first test pass written. Found uzem actually draws 224 lines. Started 8 lines earlier and held 1440 samples for 240 rows. Python tests/roms/uzebox/uzebox.py exited 0. Added test.json without pins. Next ninja-wt.cmd cx-uzebox vitrine_tests and five requested filters, then CLI. Need validate sync, input, title timing and speed.

Board build exit 0 (two narrowing warnings to tidy), [avr8] 837/837 exit 0. Running [uzebox] including 9 local titles.

[uzebox] exit 1, 75/76. Shared check_controls requires a keyboard, replace with binding checks. All 9 titles produced colours at 180 frames, MegaTris replay passed, no early audio from B.C. Dash or Block Boy. Running [allcores], [media], [starts] before fixes.

Initial [allcores] exit 1 (empty flash didn't step and manifest lacked digest keys), [media] exit 1 (MSVC span iterator assertion, identify via verbose rerun), [starts] exit 1 (SD reason prefix). Changed empty flash to execute erased words, inserted zero digest fields before pin, corrected SD reason, replaced keyboard requirement, removed warnings. Next build vitrine_cli and inspect games, then rebuild tests and repeat filters.

vitrine_cli build 0. list-cores confirms title/volume, run --help unrecognised but shows usage. About to run CLI 600 frames of MegaTris to build/uzcheck/f.png with WAV, then test-rom pictures.

600-frame MegaTris dump exit 0, 0 drops, 479564 frames stereo at 48 kHz = 9.99092 s (60.05 Hz with 262 whole lines, not 59.94). Inspected frame 600, stable title, and ROM bars. test-rom --pictures first exit 1 on zeros only, --update exit 0, --pictures now exit 0. Removed extra PNGs. Next time no-dump CLI run, inspect other titles and exercise SD/EEPROM.

CLI 600 without dump exit 0, 32 fps in /Od /RTC1 debug cache. Scrolling demo frame 300 clear, SD card demo frame 240 INIT FAILED with scratch FAT16. Shared SdCard is SDHC and lacks CMD1. uzem implements CMD1, byte addressing, one byte response delay and CCS clear. Implement legacy SPI in board folder with ImageFileSlot/DiskImage unchanged. Need optimised measurement without changing configured preset.

Implemented standard-capacity card in sd.cpp/h. Fixed exec hook firing on IRQ entry, before a fetch. Next ninja-wt vitrine_cli, verify SD with scratch image and inspect remaining games.

Legacy card CLI build 0. sdcardd/sd-card-demo.bin with --media 1=build/uzcheck/card.img at frame 240 exit 0, screenshot shows INIT GOOD, FIRST READ GOOD, sector zero contains UZETEST. Next single-frame dumps at 300, EEPROM check and local assertions.

Inspected Arkanoid spaceship, B.C. Dash title, 2048 title, Air Hockey menu, Atomix level list, Block Boy animation and video demo (white rectangle). 2048 and MegaTris Lua probes show EEPROM 5A 55. Start did not leave title. Kernel samples with PA3 low so switched shift to rising edge. Added DDRC mask, SD test, System Bus now program space to fix CLI byte column, Data Bus separate. Next verify CLI and benchmark temporary /O2 for new sources only under existing debug host. Remove temporary flags afterwards.

Two temporary optimisation attempts failed exit 1 on /RTC1 incompatible with /O2. Trying directory-local flags for the Uzebox target only, scratch build/uzcheck/CMakeLists.txt, normal ninja-wt vitrine_cli command. Restore src/cores/CMakeLists.txt block from build/uzcheck/original.txt, re-add cpu/avr8/avr8.cpp before .h in src/devices/CMakeLists.txt immediately after measurement.

Optimised CLI build exit 0. MegaTris --frames 600 exit 0, 142 fps (/O2 /Ob2 board, SD, avr8.cpp with debug host), digest 63e2d9bbed7b86b5 identical to debug 32 fps. Reverted temporary CMake changes to normal targets. Using this built CLI to recheck Start, DDRC and disassembly before rebuilding tests.

- [x] 4. P1 Start confirmed visually in both MegaTris and 2048 via probe.lua. SD marker in RAM. CLI disassemble now includes correct bytes. Balanced ROM frame end, added Start to JSON; regenerated (0), reviewed bars, test-rom --update (0), --pictures (0). Added five AVR cases including wake, SPM and prescaler. About to rebuild vitrine_tests with normal flags and repeat filters.

Normal tests build 0. [avr8] exit 1, 929/930. Test executes WDR again each PC wrap, change to a tight RJMP loop after WDR. Running [uzebox] now.

[uzebox] exit 0, 116 assertions, 4 cases. videod requires SD video data per XML, white without it. Changed watchdog fixture to NOPs after WDR so PC wrap cannot reset timer. Rebuilding vitrine_tests then repeating five tags. For [media] enable durations and fixed order to locate MSVC assertion.

vitrine_tests rebuild 0, [avr8] exit 0 with 930 assertions in 10 cases. Next [uzebox] and [allcores].

Repeat [uzebox] 0, 116 assertions in 4 cases. Running [allcores].

[allcores] exit 0, 27425 assertions in 3 cases. Next [media] --order decl -d yes, output saved in build/uzcheck/media.txt.

Media exit 1 reproduced instantly with --order decl, then *KCM* -s. Existing PC-6001 tape reader subtracts d.begin() from iterator of d.subspan at machine_tapes.cpp lines 320/349. Requested permission because outside brief. Next [starts], then remaining [media] cases excluding that case if permission absent.

[starts] exit 0, 153940 assertions. Running vitrine_tests.exe "[media]~*KCM*" --order decl -d yes to check the other cases without editing the unrelated reader.

Excluding KCM still hits same MSVC assertion (1) in Media: a small machine's tape cut anywhere is never read past its end. No failures recorded before that. Running [media]~[tape] to isolate registry and other coverage.

[media]~[tape] 198/199, exit 1. Extra null-probe bin format gave two matches for an unknown binary. Removed duplicate rows for already registered bin, hex and img, keeping specific UZE probe. CLI shelf found Uzebox games via folder. Next normal vitrine_tests build, repeat registry and affected tests and verify remaining media separately. No permission yet for unrelated tape code.

Registry rebuild 0. "Media: what isn't known*,Media: every file type*" 1289 assertions pass (0). Full [media] --order decl still exits 1 on tape iterator assertion. Drafted READMEs and docs/uzebox.md. Next vitrine_tests --input-file build/uzcheck/safe-media.txt (all 237 other media tests, count verified). This may take ~35 minutes.

237/237 remaining media tests passed (15438 assertions, exit 0). Two PC-6001 tape cases still blocked by an unrelated MSVC assertion, outside edit scope. Next normal vitrine_cli build, repeat 600-frame dump and ROM checks, inspect final pictures and git diff --check.

Normal vitrine_cli build exit 0. Running final MegaTris --frames 600 --dump build/uzcheck/f.png and test-rom --pictures.

- [x] 5. Final normal CLI run --core uzebox --media 0=tests/data/local/modern/uzebox/megatris/megatris.bin --frames 600 --firmware-dir tests/data/local/firmware --dump build/uzcheck/f.png exit 0. 600 frames, 479564 stereo samples, frames 180 and 600 identical by SHA-256. test-rom tests/roms/uzebox --pictures build/uzcheck exit 0. git diff --check exit 0. Removed extra dump PNGs. Docs and notices complete. All requested core checks green except the unrelated [media] abort reported above. No other shared device changed. Pending main session launcher photograph, optional mouse, game coverage of SD writes and a separately authorised tape reader fix. No commits.

## Style review after snapshot

1. [x] Restyle src/devices/cpu/avr8 and its tests. Preserve state keys, instruction timings and flag calculations.
2. [x] Restyle src/cores/uzebox and its tests, then run clang-format.
3. [x] Build vitrine_tests, run [avr8], [uzebox], [allcores], build vitrine_cli, test-rom without updating pins and repeat the debug MegaTris benchmark.
4. [x] Consolidate decisions, checks and timing in docs/uzebox.md. No changes to ROM or build settings.

Resumed from the snapshot diff. AVR execution, private decoder fields, named constants and CPU tests now edited on disk. Remaining work is the board and card, formatting, ordered verification and docs. No ROM or build edits.

- [x] Style phases 1 and 2. Named the AVR and board hardware constants, made CPU state and decoded operands private, extracted timer and card operations, expanded tests and comments. clang-format -i on the 11 C++ files and git diff --check both exited 0. Starting the ordered verification with ninja-wt.cmd cx-uzebox vitrine_tests.

Restyled vitrine_tests build exit 0, [avr8] exit 0 with all 930 assertions in 10 cases. Running [uzebox] now.

Restyled [uzebox] exit 0 with all 116 assertions in 4 cases. Running [allcores] now.

Restyled [allcores] exit 0 with all 27425 assertions in 3 cases. Next ninja-wt.cmd cx-uzebox vitrine_cli, test-rom tests/roms/uzebox without --update, and the same 600-frame MegaTris run.

vitrine_cli build 0 and test-rom tests/roms/uzebox 0 without --update. First debug run 0, 28 fps and digest 63e2d9bbed7b86b5. Repeating to check variation on the shared machine against the earlier 32 fps.

Second debug run 0, 26 fps, same digest. To minimise call overhead with /Ob0, take a single pointer to the bounded register file and flash bytes for each instruction, keeping the arrays private and documenting why. clang-format exit 0. Repeating all requested commands in order on these final sources, starting with vitrine_tests.

Final build vitrine_tests 0, [avr8] 0 (930 assertions). Running [uzebox], then [allcores].

Final [uzebox] 0 (116 assertions). Running [allcores].

Final [allcores] 0 (27425 assertions). Building vitrine_cli, then running test-rom without --update and timing MegaTris.

- [x] Final CLI build and test-rom tests/roms/uzebox exited 0 with the original pins. The three final 600-frame debug runs exited 0 at 31, 33 and 42 fps. Median 33 fps against the earlier 32 fps. Digest 63e2d9bbed7b86b5 throughout, zero lag frames.
- [x] The AVR, board, SD, disassembler and test restyle is complete. No change to build flags, tests/roms/uzebox, shared code outside these components or media. No commit or push.

The useful decisions, limitations, game observations, verification results and before/after measurements from this log have been folded into docs/uzebox.md. The main session can remove this progress file.
