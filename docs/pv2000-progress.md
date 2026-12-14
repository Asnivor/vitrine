# PV-2000 core work log

- **2026-12-14 — study and ROM analysis.** Read the brief, `CLAUDE.md`, `docs/code-style.md`, `licensing.md`,
  the MSX/M5/MTX cores, the shared TMS9918, SN76489, Z80 and tape deck, and MAME's `pv2000.cpp`. Hashed the
  local firmware (`pv2000_hn613128pc64.bin` = 94b5f54dd7bce321e377fdaaf592acd3870cf621) and listed the
  MAME software-list cartridges and TOSEC set. Disassembled the BIOS: memory-mapped VDP at &4000/&4001, 4K RAM
  at &7000, 16K/8K cartridge at &C000; keyboard columns selected by port &20 with high nibble on &10, low
  nibble on &20 and modifiers (Color, Func, Shift) on &40; VDP /INT raises NMI (JP 7498 -> JP 0069) and a
  keyboard-change IRQ (IM 0 -> RST 38, the keyboard/echo handler) when column &0F is selected; SN76489A on
  port &40; cassette motor/control on &00, data in/out on &60. STICK(0) reads the 8 cursor keys, STICK(1) the
  four spare direction bits (columns 6/7 bits 2-3), ATTACK reads column 8's low nibble. Next: the core
  skeleton and first boot.
- **2026-12-14 — core boots and types.** Added `src/cores/pv2000/` (`pv2000.cpp/.h`, `keyboard.cpp/.h`,
  `tests/pv2000_tests.cpp`), registered it in the core CMake/registry, the test CMake, `kKeySizes`, the
  `.osk.pv2000` theme style and the TV bezel; added a docs index row. The BIOS boots to its "0.BASIC ... CHOICE
  0~3" menu, selecting 0 shows "C83-BASIC Ver 1.0 / Ready", and typing `PRINT 6*7` on the named keys prints
  ` 42`. Dumped Galaga (MAME software list) after 240 frames and looked at its "CASIO GALAGA" title screen.
  Fixed the cassette clock: port &60 accesses are paced to a 300/1200 baud bit clock (read tick compensated
  for the CSW reader's 79-T-state sample step); SAVE writes a CSW and a WAV of the program, and LOAD reads
  both back (`10 PRINT 123` in LIST). `[pv2000]`: 10 cases, 1024 assertions, all pass. Next: CLI picture/WAV
  checks, allcores/osk, docs, notices.
- **2026-12-14 — verification and docs.** CLI 600-frame dump: 480,618 stereo frames = 10.013 s WAV; PNG shows
  the BIOS menu in the TMS9928A border. `verify-determinism` PASS (200 frames); `[allcores]` (1833 assertions),
  `[osk]` (2421) and `[firmware]` (1020) pass. Added the fast `(F)` tape test (passes). `[pv2000]` final:
  11 cases, 1398 assertions, all pass. Added `README.md`, `docs/pv2000.md`, the MAME notice/licence row and the
  `.osk.pv2000` layout cleanup. Next: frontend build and report.
- **2026-12-14 — multi-file zips and final checks.** `MediaBay::merge_files` concatenates a software-list zip's
  two 8K halves into a 16K cartridge; CLI runs of `rakugaki.zip` (Rakugaki title) and `excitem2.zip` (Exciting
  Mahjong title) now draw their pictures. The full `[.pv2000games]` survey (12 MAME entries + 12 TOSEC games)
  draws a picture for every entry. Frontend `vitrine` target builds. `[pv2000]` 11 cases/1396 assertions pass.
  Next: report; changes are uncommitted in the worktree.
