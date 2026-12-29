<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# CERBERUS core: working progress

Plan (tick a step after every piece of work and say what works, the test command and its result, and what is next):

1. [x] Read references (CAT firmware, hardware headers, CPLDs, manual, one-headed-dog emulator, local media, existing cores)
2. [x] Write the core skeleton (`cerberus.h/.cpp`, video, keyboard, cat, media) and register it
3. [x] Boot to CAT prompt; picture, colours, keyboard
4. [x] CAT commands (list/load/save/del/run/mode/fast/slow/reset/dir/format/...)
5. [x] Mailbox functions, sound, NMI
6. [x] Media slot `sd`: FAT card + single programs, type detection, writes
7. [x] Firmware shipped in `firmware/cerberus/`
8. [x] Debugger for either processor
9. [x] Test ROM in `tests/roms/cerberus/`
10. [x] Tests `[cerberus]`, local tests, starts/media/binds/presets/testrom registration
11. [x] Docs `docs/cerberus.md`, `site/machines/cerberus.md`, README, checklists
12. [x] Final builds and test runs

## Log

- (start) 2026-12-29: read CLAUDE.md, brief, code-style, ci, licensing. Beginning reference reading.

## Log

- 2026-12-29 (step 1 mostly done): studied CAT firmware (cat.ino, hardware.h, config.h, fileio.h), PLDs (FATSCUNK/FATCAVIA/FATSPACER), hardware manual memory map and video section, one-headed-dog emulator, BBC BASIC sources, card README. Findings:
  - Memory: flat 64K; 0000-7FFF low SRAM, 8000-EFFF high SRAM, F000-F7FF character memory (DP SRAM), F800-FFFF video memory (DP SRAM, screen uses F800-FCAF); 2100 adds xbus at EFFE/EFFF.
  - Mailbox: 0200 CAT->CPU flag, 0201 data; 0202 CPU->CAT flag, 0203-4 pointer; code start 0205. Vectors poked on run: Z80 0000=JP 0205, 0066=ED 45; 6502 FFFA/B=FCB0, FCB0=RTI, FFFC/D=0205.
  - Mailbox commands: 01 blocking sound, 02 load, 03 save, 04 del, 05 cat open, 06 cat entry, 7E non-blocking sound, 7F reset. Handled once per 50 Hz tick (Timer1, 20000 us), CPU paused throughout.
  - Video: PCLK 25.175 MHz, 800x525, frame 420000 PCLK = 59.9405 Hz; H<640, V<480 active; 40x30 cells of 8x8 dots shown 2x2; token from F800+VMA (VMA = 40*row+col), row of glyph = V%16>>1; colour by token: white for <8 or >=32, else (token-8)%6 of green,red,blue,yellow,cyan,magenta on black. DP SRAM contention: only *writes* to F000-FFFF are paused when the video port reads the same address (PAUSECAT/PAUSE6502/PAUSEZ80).
  - CPU clock: 8 or 4 MHz (1/1 or 1/2 of the 16 MHz oscillator divided by 4); PCLK/CPU ratio 1007:320 (8 MHz) or 1007:160 (4 MHz).
  - Tone: Arduino tone() on Timer2 (16 MHz / prescaler / 2 / (OCR+1)); handle in PCLK.
  - Processor detection rule for .bin: reachable-from-entry (0x0205) 6502 decode walk; all 6502 programs reach 0 undefined, all Z80 programs hit undefined within 20 instructions. List of each program to be put in docs/cerberus.md.
  - Disagreement: cat.ino banner filename "icon2080.img" vs maker's card "cerbicon.img" (decision: try cerbicon.img then icon2080.img).
  - Next: write core sources.
- 2026-12-29 (step 2-7 written): core sources written: video.h/.cpp, keyboard.h/.cpp, programs.h/.cpp, media.h/.cpp, cat.h/.cpp (CAT rewritten as a script interpreter over ops, mailbox, file IO via FatVolume, Buzzer), board.h + cerberus.cpp (machine, two CPUs, clocks, typist, debugger, factory). Sources pass MSVC /Zs syntax check via scratch-syntax-all.cmd. Registered: src/cores/CMakeLists.txt, registry.cpp, tests/CMakeLists.txt, starts.txt, formats.cpp, recognise.cpp, monitors.cpp. Firmware shipped in firmware/cerberus/ (6 files, README with SHA-1s); licences and sources.json, THIRD-PARTY-NOTICES updated. Test ROM written: tests/roms/cerberus/{chardefs,z80,cpu65}.asm assembled to .bin, test.json without digests yet. Unit tests written in src/cores/cerberus/tests/cerberus_tests.cpp. Docs drafts: docs/cerberus.md, site/machines/cerberus.md, docs/README.md row, docs/firmware.md section, docs/machine-checklist.md tick.
- Next: wait for BUILD-READY, build vitrine_tests, fix compile errors, run [cerberus], look at pictures with vitrine-cli, pin test ROM digests, run [allcores]/[starts]/[media]/[binds]/[presets]/[testrom], fill results in docs/cerberus.md.
- 2026-12-29 (build & first runs): first worktree build failed only on a test line (read_fat32_file argument); fixed. Built vitrine_tests and vitrine_cli. Fixed: status bar length (banner text is 21 chars), next_step keeping kSetParams values (move/save/del), emit_run_code for basic6502/basicz80 (vectors were built for the old mode), banner cerbicon.img as 38-column grid, cmdLoad writing bytes read back to the address+2 word (basic65 needs it). All [cerberus] tests pass incl. .bbc CHAIN; test ROM digests pinned and passing; [allcores], [binds],[presets], [starts] pass. [media] running in background (other cores' local media tests fail/skip: recorded_edit_tests IPF writing). Next: [testrom], media result, docs results, cleanup scratch files.
- 2026-12-29 (final): [media] passed after narrowing formats.cpp (the cerberuscard FAT probe matched every FAT disk and broke three other tests: removed; cerberus added to the prg and bbc rows instead). Golden testrom parts 2-5 (the four CERBERUS cases) passed; [testrom][allcores] passed. Pictures looked at: boot 2100/2080, cellz80, crystalz80, sokoz80, cube/hrcube/life.bbc, MAZE.PRG, DEFENCE.PRG, 6502 BASIC, test ROM 4 cases. 600 frames WAV = 10.01 s with jingle and clicks. All steps done; open items in docs/cerberus.md.
- 2026-12-29 (last): added a debugger unit test for both processors (fixed RDY polarity in the 6502 exec-report check). [cerberus]: 9 test cases, 1365 assertions pass; test-rom 4 cases pass; rebuilt vitrine_tests and vitrine_cli.
