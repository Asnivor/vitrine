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

## Third stage (written 2026-12-26 after the second build, **not built**)

- The second build (7610358) passed everything but one wrong test condition (CAT doesn't move the tape), mended.
- `capricorn.h`: the bus now hears `opcode_fetched()` and `burst_start(address_read)`, for the HP-86B's memory
  controller; a test for both.
- `hp85.cpp`: the model `hp86b` in the same class (`is86_`): its ROMs, 128K, the controller (`read_emc`,
  `write_emc`, `burst_start`), the picture (`draw86`, ports FFC0-FFC4), `keyboard_rows86()`.
- `tests/roms/hp85/hp86b.asm`/`.bin` and two cases in `test.json` without digests; two `[hp86b]` test cases; the card
  `ui/models/hp85/hp86b.png`; HP's ROMs as `tests/data/local/firmware/hp85/hp86b_*.bin`.
- To do with the build: `my-cli test-rom tests/roms/hp85 --pictures`, look, `--update`; run BASIC on `--sync
  model=hp86b`; if the HP-86B doesn't reach BASIC without its HP-IB module, see what it waits for (`--trace`).

## Fourth stage (written 2026-12-26, **not built**; the third stage's build hadn't come back either)

- `src/devices/cpu/mcs48/mcs48.h`: MOVX may go to `external_in/out(address)` of a Link that has them (optional).
- `src/devices/io/hp82937/`: the HP-IB interface (8049 + 1MB5 translator + the cable's drivers).
- `src/devices/storage/drives/hp_amigo/`: `hpib_lines.h`, `AmigoDrive` (our own, Amigo commands), tests `[amigo]`.
- `src/cores/hp85/disk_slot.h`, and in `hp85.cpp`: `has_hpib_`, ports FF58/FF59, INTRSC, the halt, slots `disk1` and
  `disk2`, the "HP-IB log" domain, the sync setting `hpib`, firmware `hp85.hpib` (local:
  `firmware/hp85/hp82937_1820-2437.bin`).
- `tests/roms/hp85/hpib.asm`/`.bin` (our 8049 program) and the HP-86B test ROM's line "HP-IB INTERFACE GOOD".
- A core test that initialises a disk, stores and loads a program on the HP-86B. **Expect it to fail at first**: it
  prints the screen and the cable's bytes. Read them, compare with `amigo_drive.h`'s table, mend the unit
  (`fill_status`, `run_command`, the poll), and say in its README what was seen to work.
- If the HP-86B hangs at start with the interface: trace (`disassemble --trace`), look at FF58/FF59 and INTRSC.

## After the build of 8dbd385 (2026-12-26)

It compiled. Seen with its CLI and HP's ROMs:
- The HP-86B **reaches BASIC with a disk in at power-on** (`DISP 6*7` answers 42, `LIST` says 126780 bytes), and its
  test ROM passes the RAM, the memory controller, the four ROMs and the HP-IB interface's 8049.
- Mended, unbuilt: the HP-86B's timers were shut off with the HP-85's ports (FF0A, FF0B), which stopped the test
  ROM at its timer; a drive with no disk let a Seek succeed, after which the ROM waited for a sector for ever
  (the machine hung at power-on without a disk); Verify now stops at the disk's end (the ROM verifies 7F00 sectors
  and asks for the address, to measure the disk); a sector cut short by END is taken; a parallel poll is in the log.
- **Open: INITIALIZE hangs.** The ROM sends Format (`18` on secondary 0C, fill DB), Seek 0, Verify, Request address,
  then `2B 00` (Initialise) and, to secondary 00, one byte `A0` with END; then it waits (the computer's ROM loops at
  7890-7897 on the translator's status, bit 7: the 8049 doesn't take the next byte). With the address after Verify
  now right this may change. If not: find what the 8049 waits for (a poll's answer? look for "p" entries in the
  log), or what a real unit does with `2B`.
- Headless tools in `out-hp80\`: `log.lua` (the cable's bytes and the screen at given frames), `screen.lua`,
  `pc.lua` (where the processor is, with a disassembly). The HP-86B's disks are media indexes 6 and 7.

## After the build of 0adfcf5 (2026-12-26)

All three mended faults were right: the HP-86B starts without a disk (BASIC by frame 900), its test ROM passes (the
digests are pinned, the pictures looked at), and on a blank disk INITIALIZE, STORE, LOAD, RUN and CAT work. The two
`[hp86b]` cases failed only because they typed after 240 frames: they now wait 900 (`kStartFrames86`).
The HP-85 with `hpib=82937` and `rom320.bin` in the drawer does the same (a test was added). **Open:** real disks;
the LIF directory for the media tool and the shelf; the bigger disk units.

## Next

1. Third build: `filter="[hp85],[capricorn],[allcores],[typing]"`.
4. The 82937 HP-IB module (MAME `src/devices/bus/hp80_io/82937.cpp` and `src/devices/machine/1mb5.cpp`, both in the
   scratch folder's list; needs the set `hp82937`) and a disk drive with LIF images (MAME:
   `src/devices/bus/ieee488/hp9122c.cpp`, `hp9895.cpp`: check each header; they need their ROM sets). The module
   interrupts through INTRSC and may halt the processor: `hp85.cpp` has the interrupt lines 6 to 9 for it.
   `hp86_rom.zip` has the HP-86's option ROMs.
5. The tape's directory for the media tool and the shelf (so `starts.txt`'s open line can go).
6. Ask the main session for tapes and disks from kaser.com and series80.org.
