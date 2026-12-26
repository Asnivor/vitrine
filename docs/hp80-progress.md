<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# HP Series 80: progress (to be removed when the group is done)

Branch `cl/hp80`, edit tree `G:\Repos\vitrine-wt\w-hp80`. Briefs: `G:\Repos\vitrine-wt\BRIEF-cl-common4.md` and
`BRIEF-cl-hp80.md`. The main session builds; ask with a `BUILD hp80 <commit> ...` line.

## Done (2026-12-26; built once at 05e707b: it compiled, the device tests passed, see docs/hp85.md)

- `src/devices/cpu/capricorn/`: the processor, disassembler, tests `[capricorn]`.
- `src/devices/storage/tape/formats/hti/` and `src/devices/storage/tape/hp1ma6/`: the cartridge's image and the tape
  unit, tests `[hti]`, `[hp1ma6]` (both also tagged `[capricorn]`).
- `src/cores/hp85/`: the HP-85A (`hp85.cpp`, `printer.h`, `tape_slot.h`), tests `[hp85]`.
- `src/cores/shared/capricorn_debug.h`.
- `tools/testrom/cpu_capricorn.py`, `tests/roms/hp85/` (ROM and `test.json`, digests pinned from 05e707b's build,
  pictures looked at).
- After the first build: the typist learns this keyboard's legends and types slowly (`src/host/typing/typist.cpp`),
  the tests pace their lines, and a track's words are a gap buffer instead of a `std::map` (the main session's request).
- Headless checks use `out-hp80\my-cli.exe run --core hp85 --firmware-dir G:/Repos/vitrine/tests/data/local/firmware
  --script screen.lua --userdata frames=a,b,c --type ...` (`screen.lua` prints the "Screen text" domain at those frames;
  `--media 0=x.hti` is the tape, `1`..`6` the drawer).
- Registered: cores and devices CMake, registry, tests CMake, shelf, media formats, monitors (`bwtv`), `ui.cpp`,
  `starts.txt`, card `ui/models/hp85/hp85.png`, documents.
- Local files: HP's ROMs in `tests/data/local/firmware/hp85/`, the option ROMs in `tests/data/local/hp80/roms85/`.
  MAME's sources that this follows are fetched again when needed (raw.githubusercontent.com, `src/mame/hp/hp80.cpp`,
  `src/devices/cpu/capricorn`, `src/devices/machine/1ma6.cpp`, `hp_dc100_tape.cpp`, `src/lib/formats/hti_tape.cpp`,
  `src/devices/bus/hp80_io/82937.cpp`).

## Next

1. Second build: the same filter, to see `[hp85]` pass with the typist's change and the new track structure (the
   test ROM's digests must not move).
2. Find out whether `Error 48 on line 9999 : END` after a program without END is the real machine's.
4. The HP-86B (MAME's `hp86b`: 64K ROMs in `mame-merged/hp86b.zip`, extended memory controller, 80-column video,
   built-in HP-IB) as a second model, then the 82937 HP-IB module and a disk drive with LIF images (MAME:
   `src/devices/bus/ieee488/hp9122c.cpp`, `hp9895.cpp`: check each header). `hp86_rom.zip` has its option ROMs.
5. The tape's directory for the media tool and the shelf (so `starts.txt`'s open line can go).
6. Ask the main session for tapes and disks from kaser.com and series80.org.
