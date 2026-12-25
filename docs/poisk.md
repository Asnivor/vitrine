<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Poisk and Elektronika MS 1502

Core id `poisk`: two home computers made in Kiev that run a PC's programs without being IBM's machine inside. Neither
has a DMA controller; their floppy disk controller is a WD1793's copy, and the processor reads the keyboard's matrix.

- The **Poisk** (Elektronmash, 1989) has an 8088's copy at 5 MHz and no text screen.
- The **Elektronika MS 1502** (NPO Mikroprotsessor, 1989) is at 5.33 MHz, with a 6845 and the PCjr's ideas.

## 1. Status

Written 2026-12-25. The tests are in `src/cores/poisk/tests/`, our own ROM in `tests/roms/poisk/`.

| | Poisk | MS 1502 |
|---|---|---|
| ROMs | two of 1991 | 5.0, 5.2, 5.21, 5.31, 5.33 (the default) |
| Memory | 128K, 512K, 640K | 96K, 608K |
| Picture | 320 dots in 4 colours, 640 in two; text through a trap | a CGA's, with 32K |
| Disks | two drives of 720K or 360K, three disk ROMs | the same, one ROM |
| Cassette | `.csw`, `.wav`, `.tzx`; saving too | the same |
| Cartridges | the maker's three tests | BASIC-K 1.1 |
| Printer | no | to a page |

Tried and working:

- **Poisk:** the One-Track System disk (M. Matasov, 1991) with its BASIC, Pascal and games; the maker's memory test and
  input and output test find nothing wrong; MS-DOS 2.11 from a PC's 360K disk.
- **MS 1502:** the same system in colour, SF-DOS 1.0, MS-DOS 2.11, BASIC-K, and all five ROMs.
- **Both:** programs saved to tape and loaded again.

Open:

- The Poisk's ROMs of 1989 (another keyboard), its sound card (B623), hard disk card and printer port aren't there.
- A disk ROM for the Poisk numbered 3.08 is known. It times the drive's steps, and finds the maker's disk card too slow.
- The maker's main board cartridge draws patterns for an oscilloscope and gives no verdict that we saw.
- The Poisk's border is black by assumption. No circuit diagram was used; what was not in MAME's drivers was read from
  the ROMs.
- `sound.imd`, the disk for the sound card, isn't one that starts.

## 2. Use

| To do | Do |
|---|---|
| Start a disk | Nothing; with the MS 1502's own ROMs (to 5.31), Enter twice, then `@` |
| MS 1502 BASIC | `B` at the monitor's `-`, or on 5.33 after "Ошибка контроллера" |
| Load a tape in BASIC | `LOAD "CAS1:",R` starts it as well |
| Load a tape on the Poisk | F1, the file's name, Enter, Enter, Play Tape; Enter starts it |
| Use a PC's 360K disk | Set the drives to 40 tracks |

- The shelf does all of that for a tape. Only the Poisk's tapes in BASIC stay: it has no BASIC without a disk.
- The MS 1502's title picture with music swallows the keys pressed while it plays.
- `Рус` (right Alt) changes to Cyrillic letters.

## 3. Hardware

**Poisk.** A write to the display's first 16K, or any access to a CGA's ports, is kept in ports 28h to 2Ah (the address
with the kind of access, and the data) and interrupts the processor by NMI. The ROM then draws the character, or changes
the mode. Bit 3 of port 68h turns that off. The timer's second counter tells the ROM when to look at the keyboard (IRQ 6).

| Ports | Poisk | MS 1502 |
|---|---|---|
| 20 | 8259 | 8259 |
| 28 | the trap | 8251 |
| 40 | 8253 | 8253 |
| 60, 69 to 6B | 8255: keyboard, mode | 60 to 63: 8255: printer, speaker, tape |
| 68, 61 to 63 | 8255: colours, speaker, beam, tape | 68 to 6B: 8255: keyboard |
| Disk | C0 to C7 | 100 to 10F, and 48 to 4F for ROM 5.33 |

**MS 1502.** A line of its text screen is 113 characters. IBM's CGA passes the sync pulses on every 16 dots; here they
must pass every 8 (`Cga::Variant::sync_dots`), or every second line stands 8 dots to the side.

The third timer output is written to tape, and the MS 1502 can listen to itself (bit 7 of port 61h). MAME doesn't model
the Poisk's writing: that it is as on a PC follows from the ROM, and from tapes that load again.

## 4. Sources

- MAME's drivers by Sergey Svishchev: `src/mame/pc/poisk1.cpp`, `mc1502.cpp` and the cards in `src/devices/bus/isa`.
- The machines' ROMs, read with a disassembler.
