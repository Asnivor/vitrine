<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Programs

Files that hold a program and where it goes in memory, without a disk or a tape. Each reader only says what is in the file: the
core puts it into memory, and the media library shows it (`src/media/contents/programs.cpp`).

| Folder | Files | Where it came from |
|---|---|---|
| `amsdos/` | the header AMSDOS gives an Amstrad CPC's files | Vitrine's own; was `src/cores/amstradcpc/media.cpp` |
| `apple1/` | the Apple 1's `.snp`, and the Woz Monitor's text (`.txt`, `.mon`, `.hex`) | Vitrine's own, the `.snp` as MAME's `apple1.cpp` (BSD-3-Clause) documents it |
| `atari_dos/` | the Atari 8-bit's `.xex`, `.com`, `.exe`, `.obx` | Vitrine's own |
| `atom_atm/` | the Acorn Atom's `.atm` | Vitrine's own; was in the core |
| `headersave/` | the Z 1013's `.z80`, `.z13` and `.tap` | Vitrine's own; was `src/cores/z1013/headersave.cpp` |
| `intel_hex/` | the Altair's and IMSAI's `.hex` | Vitrine's own |
| `mtx_run/` | the Memotech MTX's `.run` | Vitrine's own; was in the core |
| `ordos/` | the Orion-128's `.bru`, `.ord`, `.ori` | Vitrine's own; was in the core |
| `solos_ent/` | the Sol-20's `.ent` | Vitrine's own |
| `sprinter_exe/` | the Peters Plus Sprinter's `.exe` for Estex DSS, and a disk made with one on it | Vitrine's own, from programs' headers |
| `super80_ql/` | the Super-80's `.ql` | Vitrine's own; was `src/cores/super80/quickload.cpp` |
| `trs80_cmd/` | the TRS-80's `.cmd` | MAME's `trs80_quik.cpp` (BSD-3-Clause) and the Model 4 technical reference, with the shortest lengths as the real files have them; was in the core |
| `vz/` | the VTech Laser's and VZ's `.vz` | MAME `vtech1.cpp` (GPL-2.0-or-later); was in the core |
| `cosmac/` | the CDP1802 machines' `.hex`, `.ram`, `.bin` and CHIP-8 files | RCA's and Netronics' listings |
| `comx/` | the COMX-35's `.comx`, the Pecoms' `.pecom` and the TMC-600's `.tmc600` | the files themselves |
| `memory_image/` | memory as text: Intel HEX, MOS paper tape and typed listings | the makers' descriptions |

The tests are the cores' own, `apple1/tests`, `trs80_cmd/tests`, `tests/unit/media/snapshot_tests.cpp` (`vz`) and `tests/unit/media/program_tests.cpp`.
