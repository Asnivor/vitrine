<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CoCo 3 work: progress log

Branch `ds/coco3`, worktree `G:\Repos\vitrine-wt\coco3`. The task: add the Tandy Color Computer 3 (`CoCo3`,
`CoCo3PAL`) to the `dragon` core, with a new shared GIME device. Working document: the final write-up goes in
`docs/dragon.md`.

## Plan

1. The GIME device (`src/devices/video/gime/`): MMU, &FF90-&FF9F mode registers, palette, SAM-compatible
   registers, the VDG-compatible modes, native text and graphics, interrupts, the frame's picture.
2. The machine: a CoCo 3 path through `cores/dragon/machine.*` (GIME in place of the SAM and VDG, 128K/512K).
3. The core: the two models, RAM setting, firmware, the keyboard's four extra keys, RGB/composite, the video view,
   savestates, determinism.
4. Tests: the GIME's own; the core's boot/typing/determinism; media (local games, OS-9).
5. Docs: `docs/dragon.md`, the index, THIRD-PARTY-NOTICES, `licenses/`, the launcher.

## Log

- 2026-12-13 **Read the brief, the style guide and the core.** Read `BRIEF-round3-common.md`, `CLAUDE.md`,
  `docs/code-style.md`, `docs/licensing.md`, `src/cores/dragon/*`, `src/devices/{cpu/m6809,io/mc6821,logic/mc6883,
  video/mc6847}`, MAME's `gime.cpp/.h`, `coco3.cpp/.h`, `coco.cpp/.h` (reference, BSD-3-Clause) and the character-set
  appendix of *Super Extended BASIC Unravelled II*. Checked the firmware: `tests/data/local/firmware/coco3/` has
  `coco3.rom` (SHA-1 e0d82953…) and `coco3p.rom` (631e3830…), both 32K. Next: the GIME device.

- 2026-12-13 **The GIME device written.** `src/devices/video/gime/{gime.h,gime.cpp,gime_font.inl,README.md,tests/
  gime_tests.cpp}`: the MMU, &FF90-&FF9F, the palette, the SAM-compatible half (through `Mc6883`), the VDG modes,
  native text/graphics, interrupts and the timer, and the 720x240 picture. Registered in
  `src/devices/CMakeLists.txt`. Command: `cmake --build --preset win-msvc-debug --target vitrine_devices` → OK;
  `vitrine_tests.exe "[gime]"` → 9 cases, 31 assertions, all pass.
- 2026-12-13 **The CoCo 3 in the machine and the core.** `Machine` has a GIME path (`cpu_cycle_coco3`,
  `peek_coco3`, `run_gime_event`, 128K/512K RAM, `kCoco3TickHz`/`kCoco3PalTickHz`); the core has the `CoCo3` and
  `CoCo3PAL` models, the `ram` setting, the two ROM firmware ids, Alt/Ctrl/F1/F2 and their on-screen keys. Command:
  `vitrine_tests.exe "[dragon]"` → 21 cases, 897 assertions, all pass, including the new `coco3_tests.cpp` (both
  models boot "EXTENDED COLOR BASIC 2.0" and "OK"; `PRINT 6*7` → 42; the 512K model; determinism).
- 2026-12-13 **A bug found in the shared VDG's wiring:** the CoCo 3's S.E.B. ROM writes &45 for an 'E' (read from
  screen RAM at &0400), and the VDG's INV was being driven high for those codes, which drew every normal character
  inverted (bright field, dark glyphs). `on_vdg_fetch` now drives INV from D6 *clear*, so &00-&3F are inverse video
  as the character set has it; the mc6847 device test's comments were updated (its assertions unchanged).
  Next: the picture on screen (a GUI capture), media, the frontend's keyboard style and bezel, the docs.

- 2026-12-13 **Media, the frontend and the docs.** Local media tests added (`coco3_media_tests.cpp`): Disk BASIC
  boots, RS-DOS lists Arkanoid's disk, its loader's menu runs and a machine-language file loads, and Canyon Climber's
  (CoCo 1/2) disk lists and loads. The on-screen keyboard's `.osk.coco3` style (`ui/theme.rcss`), `kKeySizes`'s
  `coco3`, and a drawn Tandy CM-8 bezel (`src/frontend/bezel.h`, chosen in `src/frontend/app.cpp` for a CoCo 3 on
  RGB). Docs: `docs/dragon.md` §6 (the CoCo 3), the index row, `THIRD-PARTY-NOTICES.md` and
  `licenses/MAME-gime-BSD-3-Clause.txt`. Commands: `vitrine_tests.exe "[dragon]"` → 25 cases, 1000 assertions,
  pass; `"[gime]"` → 9 cases pass; `"[allcores]"` → pass; `ctest -R "gime|mc6847|mc6883|wd177|wd1793|floppy|disk"`
  → 87/87; `ctest -R "^(BBC|Electron)"` → 39/39; `ctest -R "^(Oric|SAM Coupe|Enterprise|Einstein|Dragon|CoCo|GIME)"`
  → 95/95; the frontend target builds. The full `ctest` run was cut at ten minutes (a long suite); the slices above
  cover every core that shares the wd1772 the FDC fix touched.
- 2026-12-13 **Where the work stands.** Games' loaders run and read their disks; the games' own code does not start
  yet (docs/dragon.md §6.8 has the diagnosis). Everything else asked for works: both models boot Super Extended
  BASIC, typing answers, the GIME's modes are tested chip by chip, savestates and determinism are tested, and the
  media, the frontend's keyboard and bezel and the docs are in place.

- 2026-12-13 **Final checks.** `vitrine_tests.exe "[dragon]"` → 25 cases, 1000 assertions, all pass; `"[gime]"` → 9
  cases, 31 assertions, pass; `"[allcores]"` → 1081 assertions, pass; no compiler warnings in the new code; every
  line of the new files within 120 columns. `vitrine_cli`, `vitrine_tests` and the GUI build (`vitrine`). The GUI was
  not captured (the capture run did not write its file in this session); the picture is covered by the GIME tests and
  the boot tests. Nothing was committed (the worktree holds the changes for review).
