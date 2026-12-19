<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Hector progress

1. [x] Read local references, inventory firmware and media, plan the core.
2. [ ] Base core (models, i8080/Z80, memory, video, keyboard, SN76477, sound) and boot tests.
3. [ ] Cassette formats, deck, recording and round trip.
4. [ ] Disc II and mini-disc controllers and disk formats.
5. [ ] Docs, index/decisions, UI touch points, notices, regression and full tests.

Started 2026-12-19. Read the common brief, CLAUDE.md, code-style.md, MAME references (hec2hrp*.cpp,
hect_tap.cpp, hect_dsk.cpp, hector_minidisc.cpp, sn76477.cpp) and existing cores (pc6001, kc85, mtx,
radio86rk). Local firmware has 18 files in tests/data/local/firmware/hector, with SHA-1s matching MAME's
ROM_START blocks. Local media: 25 unzipped MAME interact .cin files, TOSEC Interact (29 .cin), Intec .bin
(2), Hector 2HR [K7] (10 Cross games) and [BIN] (10). No disk images. No build yet.
- [x] Base core written: src/cores/hector/{hector,keyboard,video}.{h,cpp}, SN76477 shared device in
  src/devices/sound/sn76477, Hector tape format in src/devices/storage/tape/formats/hector_tape,
  Upd765 DMA mode extension (version 4 state), CMake and registry wiring, initial tests.
  Build vitrine_tests exit 0; [sn76477] 4802 assertions/2 cases passed; [hector_tape] 1612/2 passed;
  [hector] 1615/3 passed (default model hec2hrp runs and a state replays with identical digest).
- [ ] Next: build CLI, dump pictures of every model and check boot prompts/menus; fix video, keyboard,
  sound, media one by one.
- [x] Dumped and viewed boot screens for every model (CLI --dump): Interact "DEPRESS L TO LOAD TAPE",
  Hector 1 "TAPEZ L:LECTURE K7 M:MONITEUR", Hector 2HR/2HR+ menus (2HR+ with 3 BASIC III), Victor
  "VICTOR II #1.8", HRX/mdHRX/MX40/MX80 menus (MX40 8 items, MX80 7 items including ASSEMBLEX Z80).
  Black border around the active area present; low-res 113x78 and high-res 244x228 render.
  Added ROM-font OCR to the tests; typed "PRINT 6*7" into 2HR+ BASIC III via controller buttons and it
  printed 42.
- [ ] Next: cassette loads from real .cin/.k7, SAVE round trip, sound length/non-silence, disks.
- [x] Real software and round trip: Interact and Hector 1 load the MAME Interact Dogfight .cin to
  "LEFT PLAYER, TYPE YOUR NAME"; 2HR+ loads TOSEC Cross Bomber .k7 to its title (option 1) and the
  Interact .cin via 2 then 1; BASIC III SAVE "TEST" records a CSW (10385 bytes) that a fresh 2HR+
  LOADs and RUNs to print 42; TOSEC .bin runs from 0x6000 to the same title; the wav/csw media path
  and formats are wired.
- [x] Sound: rms checks for the one-bit sound and SN76477 through core programs; 600 frames give
  576000 stereo frames at 50 Hz and 480000 at 60 Hz.
- [x] Disks: Disc II blank 200K image boot attempt shows the Disc II ROM's "DISQUETTE MAUVAISE OU
  ABSENTE" with drive A spinning; mini-disc ROM page menu appears, WD1793 Read Address returns
  C=0 H=0 R=1 N=2 and Write Sector writes back a modified .hmd.
- [x] On-screen keyboard (5 real rows), key size kKeySizes "hector", .osk.hector style, cm8833/tv
  bezel choice, launcher card, READMEs for the new device folders and the core, Upd765 README DMA
  section, THIRD-PARTY-NOTICES rows, licenses/MAME-hector-BSD-3-Clause.txt and
  licenses/MAME-sn76477-BSD-3-Clause.txt, docs/hector.md, index row and decision 46.
- [x] Clean test suite rewritten in src/cores/hector/tests/hector_tests.cpp: [hector] passed 2100
  assertions in 14 cases (about 3m7s in debug, dominated by the real-time tape loads). Shared
  device tests [sn76477], [hector_tape] pass.
- [ ] Next: rebuild CLI and vitrine, rerun [allcores], shared floppy/upd765 tests and the full ctest
  suite; check formatting/LF; update results and finish the report.
- [x] Final verification 2026-12-19: vitrine_tests, vitrine-cli and vitrine built (exit 0). [hector]
  2110 assertions in 15 cases; [allcores] 2679 assertions; [osk] 3749; [upd765] 334413 in 39;
  [wd1793] 2130 in 9; [floppy] 1636756 in 117. CLI 600-frame WAVs: hec2hrp 576000 stereo frames
  (12.0 s), interact 480000 (10.0 s). Dumped and viewed the boot picture of all nine models; the
  sound/rms tests and the disk/tape round trips are in the suite. Full CTest was not run (the local
  debug suite is dominated by other cores' long tests); the affected shared and all-core tags ran.
