# 68000 machines: progress (working notes)

For whoever resumes this group (`cl/m68kbox`, tree `G:\Repos\vitrine-wt\w-m68kbox`). Briefs: `BRIEF-cl-common4.md`,
`BRIEF-cl-m68kbox.md` beside the tree. The main session builds; ask with a `BUILD m68kbox <commit> ...` line.

Order: Sage II, then Corvus Concept; ask before the Dimension 68000 and the ABC 1600.

## Sage II (`sage2`)

- 2026-12-26: first build (b43a590) compiled at once; `[allcores]` passed. The ROM runs (banner, memory, debugger, disk
  reads). Both systems stopped in their BIOS; two fixes made and **waiting for the second build**:
  `ready_changes_share_irq` on the uPD765, and TxRDY's edge at each character written (`write_serial`).
- Test ROM: its words pass on the first build except "8251 INTERRUPT", which needs the second fix. Digests still to come
  (`test-rom --update` with the second build, after looking at the pictures).
- No card: Commons has no Sage II (see `ui/models/README.md`, "Not pictured").
- Handy for looking: a Lua script that prints the "Terminal" domain's 24 rows after N frames
  (`vitrine-cli run --core sage2 --firmware-dir ... --media 0=<disk> --script scr.lua`; `--media` takes the slot's number).
- Local files: ROMs in `tests/data/local/firmware/sage2/`; disks unpacked to `tests/data/local/m68kbox/sage2-disks/`
  (`cpm68k/master-c.imd` boots CP/M-68K, `psysiv13/system.imd` the p-System IV.13, `psysiv21/dk0134b.imd` IV.21).
- Second build (3d10548): both systems reach their prompts, the rename is written back, the test ROM's digests are
  pinned, the tests' words are the screen's. **Full suite asked for.** After it: the Corvus Concept.
- Left for the Sage II: a card if a free photograph turns up; nothing else known.
- Facts found in the ROM (addresses are the ROM's): memory sized by write and read at `01A2`; terminal set up at `02A0`
  (U75 counter 1, mode 3, divisor from J7; 8251 mode 6E or 7E, command 25); disk bytes taken by polling FDI in the second
  8255 at `1672`, then TC pulsed; the controller is reset and let go at `1788`. The systems' BIOS programs the 8259
  with 12, 00, mask, and its handler sends the poll command 0C and then 20.

## Corvus Concept (`concept`)

- 2026-12-26: core (`src/cores/concept/`: `concept.cpp`, `keyboard.*`), the clock chip that was there (`devices/rtc/mm58174`), the
  6551's receiver and its interrupt (`devices/io/mos6551`), tests, our own test ROM (no digests yet) and documents
  written; **first build asked for, nothing has run**. The C++ namespace is `corvus` (`concept` is a keyword).
- Local files: ROMs in `tests/data/local/firmware/concept/` (the card's PROM `ff01.bin` made from its known contents,
  SHA-1 checked); CCOS 1.1a's twelve disks from archive.org in `tests/data/local/m68kbox/concept-disks/` (`FBOOT.img`
  starts).
- First build (03cd895): the test ROM draws all its lines; the boot ROM tests the machine for six seconds, shows
  "ALL SYSTEM TESTS PASSED" and "FLOPPY DISK BOOT", then "BOOT ERROR": its RESTORE with verify (`0118D2`) found no ID,
  because `DiskStation`'s WD1793 reads no single density. Moved to `FluxStation` (WD1772 device as a 1793, high density
  rate, tracks from `build_fitting_track(.., fm, high density)`); **second build asked for**.
- Second build (8c3f9ff): still "BOOT ERROR". Found with a program put into the machine's RAM by a Lua script (PC set
  to it; results read back from RAM): the card reads IDs and sectors of `FBOOT.img` well, and a RESTORE with verify takes
  12 ms. The fault was my reading of the density bit: the ROM writes C0 (`0116D4`), bit 7 set for single density, and E0
  when it has done. Mended; **third build asked for**.
- That way of experimenting is worth keeping: assemble with `tools/testrom/asm.py x.asm x.bin` (org in RAM), and a Lua
  script that runs to the ROM's prompt, writes the bytes to "System Bus", `emu.setregister("PC", ...)`, runs on and
  prints the RAM where the program left its results. I/O can't be hooked from Lua, but the machine's own code can do it.
- Third build (d696370): CCOS boots without hooks; the dispatcher, the volume's list and the file manager seen in
  pictures; a deleted file is gone from the list. Test ROM's numbers and digests pinned (it passes without --update).
  A write-back test added (not yet built). 590 fps. **Full suite asked for.** Left: a card, if a photograph turns up.
- Facts from the boot ROM (level 8, addresses its own): the key tables at `0109F0` (plain) and `010990` (shifted) are
  indexed by the keyboard's byte without bit 7, which is set for a key going down (`01085A`); FE, FD, FC in the tables
  are shift, Ctrl and Caps Lock. A slot's card is known by eight bytes of its ROM (`0102D2` on): `CORV` `US01` is the
  8-inch floppy card, `US02` the 5.25-inch one, and 6502 code (A9 20 A9 00 A9 03 A9 3C) a hard disk card.

## Dimension 68000 (`dim68k`)

- What the set has, and why the machine is built, is in `docs/dim68k.md`, "What was found": CP/M-68K needs none of
  the processor cards.
- 2026-12-27: core (`src/cores/dim68k/dim68k.cpp`), a new shared device (`devices/io/mc68681`, the DUART: none was
  there), test ROM with its own character ROM (no digests), tests and documents written; **first build asked for,
  nothing has run**.
- Local: ROMs in `tests/data/local/firmware/dim68k/`; disks unpacked to `tests/data/local/m68kbox/dim68k-disks/`
  (`cpm124/system.imd` is the newest system disk).
- First build (ce4e46b): compiled at once; the test ROM draws all its lines (numbers now in `test.json`); the real ROM
  welcomes and loads the boot sectors, then "ADDR ERR?". Cause: the ROM pulses the terminal count before it takes a
  sector's last byte, and our uPD765 dropped that byte (every sector's last byte was FF). Mended in the core
  (`count_after_byte_`). With a Lua stand-in the loader got further and said "disk boot error": its own read loop is
  the same and wasn't stood in for.
- The keyboard now runs its 8048 (`keyboard.h`; firmware `dim68k.keyboard`, `dim68k.keyboard_table`, local), with the
  machine's 84 keys in their rows; the test ROM has an 8048 program of its own (`tests/roms/dim68k/keyboard.asm`;
  `movd` added to `tools/testrom/cpu_mcs48.py`). **Second build asked for.**
- Second build (ebc56af): the test ROM passes all its words with our own keyboard program (only digests missing).
  The loader still said "disk boot error": it seeks to twice the cylinder (the drives have 80 tracks), so
  `two_steps_for_40_tracks` is now set. With a Lua stand-in for that (the seek's D1 halved at `FF0CC8`) **CP/M-68K 1.24
  boots to `A>`** with its banner and status line; its text is at RAM `0200`, as the ROM's. No interrupt is needed.
- The real keyboard program sent FF for every key: the EPROM's address had the keys' inputs mixed into it; it is port
  1's latch alone now. Not yet seen working. **Third build asked for.**
- Third build (645663c): CP/M-68K boots for real. Keys still came out as FF. Found off line, with a small MCS-48
  interpreter in Python run on the real program: it reads port 2's low half for options, and with bit 3 high sends at
  9,600 baud by a loop of its own. Those pins read low now (`Link::port_in`). The interpreter then gave 61 for A, 0D for
  RETRN, 80 for shift and F1, 21 for shift and 1, 03 for Ctrl and C. **Fourth build asked for.**
- Fourth build (cc41359): keys arrive and echo ("A>dir *.sub"), but RETRN came as a 2: with the option pins all low the
  program uses a table of its own (0D), and the computer's ROM wants the EPROM's code (CD). The pins read 6 now (EPROM
  codes, 300 baud, repeat), checked in the off-line interpreter: A 61, RETRN CD, Ctrl+C C3, a held key repeats twelve
  times a second. **Fifth build asked for.** The interpreter is not kept in the repository (a scratch script, about 150
  lines of Python: an MCS-48 subset, the matrix, the EPROM and the line's decoder).
- Fifth build (3cb98ce): every `[dim68k]` test passes. Seen with its program: a whole directory, `STAT A:`, F1 giving
  `DIR A:`, UniBasic (`BASIC`), `RUN COLORDEM.BAS` and its sixteen colour bars. 713 fps (12 times real time). Test
  ROM's digests pinned. Added after it, not yet built: mixed mode's four text rows, and a test that runs the colour
  demonstration. **Full suite asked for.**

## ABC 1600

Not started; the main session is to be told before it is.
