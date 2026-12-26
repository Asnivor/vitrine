<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# HP Series 80: progress (to be removed when the group is done)

Branch `cl/hp80`, edit tree `G:\Repos\vitrine-wt\w-hp80`. Briefs: `G:\Repos\vitrine-wt\BRIEF-cl-common4.md` and
`BRIEF-cl-hp80.md`. The main session builds; ask with a `BUILD hp80 <commit> ...` line.

## Done (written, 2026-12-26; nothing built yet)

- `src/devices/cpu/capricorn/`: the processor, disassembler, tests `[capricorn]`.
- `src/devices/storage/tape/formats/hti/` and `src/devices/storage/tape/hp1ma6/`: the cartridge's image and the tape
  unit, tests `[hti]`, `[hp1ma6]` (both also tagged `[capricorn]`).
- `src/cores/hp85/`: the HP-85A (`hp85.cpp`, `printer.h`, `tape_slot.h`), tests `[hp85]`.
- `src/cores/shared/capricorn_debug.h`.
- `tools/testrom/cpu_capricorn.py`, `tests/roms/hp85/` (ROM and `test.json`, **no digests yet**).
- Registered: cores and devices CMake, registry, tests CMake, shelf, media formats, monitors (`bwtv`), `ui.cpp`,
  `starts.txt`, card `ui/models/hp85/hp85.png`, documents.
- Local files: HP's ROMs in `tests/data/local/firmware/hp85/`, the option ROMs in `tests/data/local/hp80/roms85/`.
  MAME's sources that this follows are fetched again when needed (raw.githubusercontent.com, `src/mame/hp/hp80.cpp`,
  `src/devices/cpu/capricorn`, `src/devices/machine/1ma6.cpp`, `hp_dc100_tape.cpp`, `src/lib/formats/hti_tape.cpp`,
  `src/devices/bus/hp80_io/82937.cpp`).

## Next

1. First build: `targets=vitrine_tests,vitrine_cli filter="[hp85],[capricorn],[allcores]"`. Mend what fails.
2. With `out-hp80\vitrine-cli.exe`: `test-rom tests/roms/hp85 --pictures <dir>`, look, then `--update` and commit the
   digests. Take pictures of BASIC (`run --core hp85 --type ... --dump` or a screenshot) and of the printer's paper.
3. Time a release run (at least 1.5 times real time; it should be far more).
4. The HP-86B (MAME's `hp86b`: 64K ROMs in `mame-merged/hp86b.zip`, extended memory controller, 80-column video,
   built-in HP-IB) as a second model, then the 82937 HP-IB module and a disk drive with LIF images (MAME:
   `src/devices/bus/ieee488/hp9122c.cpp`, `hp9895.cpp`: check each header). `hp86_rom.zip` has its option ROMs.
5. The tape's directory for the media tool and the shelf (so `starts.txt`'s open line can go).
6. Ask the main session for tapes and disks from kaser.com and series80.org.
