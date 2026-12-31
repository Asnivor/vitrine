# Corvus Concept

**Status (2026-12-27): works.** The boot ROM tests the machine (six seconds), says "ALL SYSTEM TESTS PASSED" and
"FLOPPY DISK BOOT", and loads CCOS 1.1a from `FBOOT.img` in under two minutes: the windows, "CC.DISPAT [1.3] Select
function:" and the function keys' labels. The dispatcher lists the volume (F5), runs the file manager from the disk
(`CC.FILMGR`), and a file deleted there is gone from the written disk image. About 9.8 times real time. Our own test
ROM passes with its digests pinned. No card: no free photograph was found.

## The machine

Corvus Systems (San Jose), 1982: a 68000 at 8.18 MHz with 512K of RAM, a monitor of 720 by 560 dots that could stand
upright or on its side, a detached keyboard with ten labelled function keys, two serial ports, a clock, and four slots
of the Apple II's shape. It was built for Corvus's Omninet and hard disks; its system is CCOS (a Pascal system with
windows), and CP/M and the p-System were sold for it. One model, `concept`.

## The hardware as emulated

| Address | What |
|---|---|
| `000000` | the boot ROM's first eight bytes, then 4K of static RAM |
| `010000` | the boot ROM, 8K |
| `020000` | MACSBUG, 8K, where fitted (a setting) |
| `030000` | the slots' registers, 32 bytes a slot (slot 4 at `030080`) |
| `030200` | the slots' ROMs, 512 bytes a slot (slot 4 at `030800`) |
| `030A00` | the slots' interrupt requests |
| `030C00` | the clock chip's register that the latch at `030F81` chose |
| `030F01` | 6551, the keyboard |
| `030F21`, `030F41` | 6551, serial ports 0 and 1 |
| `030F61` | 6522: port A's and B's inputs, the timers, the shift register to the speaker |
| `080000` | 512K of RAM; the picture is its first 53,760 bytes |

Everything in `030000` is on the low byte of its word. Interrupts are by autovector: 6 the keyboard's 6551, 5 the
6522, 4 and 2 the serial ports' 6551s, 1 the slots (no card asks).

- **The picture** is 720 by 560 dots from lines of 96 bytes (768 dots, the first 48 not shown), scanned from the far
  end of the memory: the first byte is the right end of the bottom line. A set bit is a lit dot. 578 lines of 236
  processor cycles make 59.98 pictures a second. Only the monitor lying on its side (landscape) is there.
- **The 6522** runs at an eighth of the processor's clock. Port A reads 01 (Omninet ready, the serial lines low), port
  B has the two boot switches in bits 6 and 7. CB2, which the shift register drives, is the speaker.
- **The keyboard** has a processor of its own, which is modelled by what it does: a byte for each key that goes down
  (its place in the matrix of twelve rows of eight, with bit 7 set) or comes up, about sixty a second. The codes are
  the places in the boot ROM's own tables (`0109F0`).
- **The clock** is an MM58174 (`devices/rtc/mm58174`), started at the date of a setting.
- **Slot 4** has Corvus's 8-inch floppy controller: a WD1793 (the one that follows the disk's cells, on a
  `FluxStation`, since the plain one reads no single density) with a register beside it (the drive, the side and the
  density; DRQ and INT, which the program watches). The boot ROM writes C0 to that register
  before it reads a disk (`0116D4`): bit 7 is single density and bit 6 the 8-inch drive, as MAME's card says. Bit 5
  ("motor off", set by the ROM when it has done) is not followed: the 8-inch drives' motors always turn. Drives of 77 tracks, one side, 26 sectors of 128 bytes in single
  density. The card's PROM is eight letters, `CORVUS01`, by which the boot ROM knows it (`01030A`).

Decisions and assumptions:

- Addresses with nothing read 0, as in MAME's driver; there are no bus errors.
- The serial ports have nothing on their lines. Omninet, the hard disk card and the 5.25-inch floppy card (`CORVUS02`)
  are not there: we have no media for them.
- The 6551's transmitter never interrupts (the shared device has none); the receiver's interrupt is new in it.
- The function keys are on Alt and a digit on the PC's keyboard, as the PC's own function keys are Vitrine's.
- The 6522's "video off" and "video address" outputs (port B, bits 0 to 2) do nothing yet.

## References

- MAME `src/mame/concept/concept.cpp`, `concept_m.cpp` (GPL-2.0-or-later, Raphael Nabet, Brett Wyer);
  `src/devices/bus/a2bus/corvfdc01.cpp` (BSD-3-Clause, R. Belmont); `src/mame/concept/concept_kbd.cpp` (BSD-3-Clause,
  AJR). Licence files: `licenses/MAME-concept-GPL-2.0-or-later.txt`, `licenses/MAME-concept-cards-BSD-3-Clause.txt`.
- The machine's boot ROM, read as a program for what it asks of the hardware.

## Firmware

| Id | File | SHA-1 |
|---|---|---|
| `concept.boot8_high`, `_low` | `bootl08h`, `bootl08l`, 4096 each | `b20ba18564672196076e46507020c6d69a640a2f`, `de0c7eaacaf4c0652aa45e523cebce2b2993c437` |
| `concept.boot7_high`, `_low` | `cc07h`, `cc07l` | `b12e1580220242d34eafed1b486cebd89e823c8b`, `0ea12ef13b0d11fcd83b306b3a1bb8014ba910c0` |
| `concept.boot6_high`, `_low` | `cc06h`, `cc06l` | `1199a38ef3e94f695e8da6a7c80c6432da3cb80c`, `c3278bf23b3b1c35ea1e3da48a05e877862a8345` |
| `concept.fdc01` | `ff01.bin`, 32 bytes | `b1e1e8a10618588b1b44b3be5d88857497f30b33` |
| `concept.macsbug_high`, `_low` | `mb20h.bin`, `mb20l.bin` (optional) | `88211e5f59887928c557c27cdea674f48bf8eaf7`, `3e8b8b5950b5359203c054f94af1fc5b8f0495b9` |

All from MAME's `concept` set but the card's PROM, which MAME keeps with the card. That file is `CORVUS01` and 24
bytes of FF: made here from what the boot ROM compares, and its SHA-1 is the one MAME gives. Local only.

## Controls and settings

The keyboard's 91 keys ("Key A", "Key F1", "Pad 7", "Key Command"...), Reset and Power.

- Sync settings: `model`; `rom` (level 8, 7 or 6); `boot` (the floppy, or the ROM asks); `macsbug`; `clock_start`.
- Settings: `phosphor`, `volume`.

## Media

`disk1` and `disk2`: 8-inch disks of one side in single density, 256,256 bytes, as plain sectors (`.img`), `.imd` or
`.td0`. A written disk is kept as `.img`. A CCOS boot disk in the first drive starts by itself.

Local: Corvus's CCOS 1.1a distribution, twelve disks, from archive.org (`corvus-ccos-11a-system-distribution`), in
`tests/data/local/m68kbox/concept-disks/`. `FBOOT.img` is the one that starts.

The ten others that are here were each put in the second drive, where CCOS mounts and lists them (F5). F4 (SetVol) makes
one the current volume, where its programs look for their files; then a name runs one:

| Disk | What ran |
|---|---|
| `FEDWORD` | the editor, `ED` |
| `FPASCAL` | the Pascal compiler, and LogiCalc (`LC`) |
| `FFORTRN` | the FORTRAN 77 compiler |
| `FCCSYS3` | the assembler. Named without a file, `ASM68K` copies a name that it never set and overruns its own stack |
| `FCCSYS4` | the code generator, `CODE` |
| `FPSYS` | the UCSD p-System IV.12 to its command line |
| `FCCSYS1` | Corvus's management menu, `CC.C2MGR` |
| `CPMDIST` | `CC.CPM`, which asks for a CP/M system disk; we have none |
| `FCCSYS2`, `FSYSGEN` | `PARMGR`, `MIRROR` and `VOLUTIL` start and stop with "Range error". They look after a Corvus hard disk, which isn't modelled: that is probably why |

## Tests

`src/cores/concept/tests/concept_tests.cpp` (`[concept]`, local firmware and disks): the boot ROM's screen; CCOS to its
dispatcher and F5; the file manager deleting `SYSTEM.UPDATE`, checked in the written image's directory (24 files, then
23); a replay from a state while the disk is read. The screen is a bitmap, so the tests count lit dots and compare
pictures; what the pictures say was looked at by eye (the dispatcher, the volume's list of 24 files, the file
manager's keys, its two questions, the list of 23).

Our own test ROM, `tests/roms/concept/` (two cases): static RAM, memory, the boot switches, the 6522's timer and
interrupt, the clock's date, the serial chips' status, the card's PROM and its WD1793, a note, six keys.

## Using it

A CCOS boot disk in the first drive starts by itself. At "Select function:" a program's name runs it (`CC.FILMGR` is
the file manager); the function keys are Alt and a digit. `FBOOT.img` is the disk that prepares a Corvus hard disk,
which is not emulated, so it says "Mount Constellation II volumes ..." and goes on without one.

## Open items

In the issue tracker, under [`core: concept`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+concept%22).
