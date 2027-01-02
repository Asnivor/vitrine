<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Poly-88 and Poly-8813 (`poly88`)

**Status:** the monitor with its front panel, Tiny BASIC from the ROM sockets, tapes in both of the machine's modes,
PolyMorphic's BASIC from its tape and BASIC programs from theirs. The Poly-8813 with its three disk drives: Exec, BASIC,
games and PolyMorphic's own Confidence Disk, which finds nothing wrong with the machine. Not there: a
printer, the later controllers for larger disks, CP/M (not tried).

PolyMorphic Systems' computer of 1976: an 8080A at 1.8432 MHz in a small orange S-100 box, sold round the company's
Video Terminal Interface board, which gives the picture and takes the keyboard.

## The machine

| Address | |
|---|---|
| 0000-03FF | the monitor (version 4.0) |
| 0400-0BFF | two more ROM sockets: Tiny BASIC |
| 0C00-0FFF | the board's 512 bytes of RAM, twice |
| 2000 upwards | RAM cards of 16K (`ram`: one to three) |
| F800-FBFF | the video board's memory: 16 lines of 64 |

| Port | |
|---|---|
| 00, 01 (and 02, 03) | the cassette interface's 8251 |
| 04-07 | written: the baud rate; bit 5 takes the board's ROM and RAM out of the memory |
| 08-0B | written: the interrupt is put out |
| 0C-0F | written: the single step, which gives RST 7 after one instruction of the program |
| F8, F9 | the keyboard's code, and bit 0 low while one waits |

A byte of the screen with bit 7 set is a letter of the MCM6571 (7 by 9 dots in a cell of 10 by 15; the letters with
tails are drawn three lines lower). Without it, its low six bits are six blocks, two across and three down, dark where
the bit is set: 128 by 48 blocks over the whole screen.

The interrupts are restarts, the lowest first: RST 4 the 8251, RST 5 the keyboard, RST 6 the mains' 60 Hz. The keyboard
is a plain ASCII one (`AsciiKeyboard`); its capitals lock is down, as the monitor and the BASICs want capitals.

**The cassette.** A tape is a `.cas` file: the characters as the 8251 would have had them from the interface, sync
bytes and all, which is how the tapes in circulation are kept. It turns while the 8251's receiver is on and gives one
character in each character's time: eleven bits at 300 baud in "byte" mode, eight at 2400 in "Polyphase". The same file
loads in either mode, since the two differ in how the bits are recorded and not in what they say. If the program hasn't
taken a character when the next is due, the tape waits (a real one would have lost it). The 8251 is modelled as far as
the tape needs: its mode and sync characters, hunting, the receiver, and the send buffer's "ready" bit, which
PolyMorphic's BASIC keeps busy so as to get no interrupts for sending. What is sent while sending is on is recorded, a
character in the same time, after what the tape holds already.

## The Poly-8813

The same boards in a larger case with up to three disk drives (1977), sold with memory for the "System 88"
software. Set `model` to `Poly-8813`; it has 56K then unless told otherwise.

| | |
|---|---|
| 0400-0BFF | the two ROMs of the disk system, in the BASIC's sockets |
| 1800-1BFF, ports 18 and 19 | the video board and its keyboard |
| 2000-FFFF | up to 56K of RAM |
| ports 08-0F, read | the board's ROM and RAM in (08) or out (0C) of the map, for CP/M |
| ports 20, 21, 28-2B | the disk controller, which gives RST 2 at every sector ([its README](../src/devices/storage/floppy/controllers/poly_mini/README.md)) |

Disks are `.pm` images (`.pms` for the PolyLetter's), the 350 sectors in order, or fewer. A system disk in drive 1 starts
by itself, to Exec's `$` or to the disk's own program (`INITIAL`). `L` lists drive 1, `L <2<` drive 2; `BASIC` starts
BASIC, where `LOAD,<2<NAME` loads from drive 2 and `SAVE,NAME` saves.

Found with the disks:
- `SYSTEM.PM`, `SOURCE.PM` and `sm36src.pm` have 500 to 1,000 sectors, for the drives of Bob Bybee's emulator. The real
  ones hold 350, so they are refused with that reason. `EXEC961.PM` is a system disk of the same time that fits.
- *Startrek* on `GAMES4D1.PM` stops with "I can't find that line": the copy in the directory ends with the disk, at line
  3170 of 9999. The whole one is there too, but deleted.
- The Confidence Disk calls the write protection "bad" unless the disks are protected, as its manual says.

## Using it

- At switch-on the monitor shows a cursor and waits. **Ctrl-Z** is the front panel: the registers and the memory at the
  program counter; `L` and an address shows memory there, `I` enters bytes, `S` and a register's letter sets it, `G`
  goes on, `X` runs one instruction.
- **Ctrl-C** starts Tiny BASIC (its ROMs put themselves in the keyboard's way at a reset).
- **P** or **B**, a tape's name and Return loads it in Polyphase or byte mode and runs it; with no name the monitor only
  lists the records that pass. Starting a tape from the shelf types `P` and the name in the tape's first record.
- PolyMorphic's BASIC (`BASIC.CAS`) loads its programs with `LOAD name` (in byte mode: a few minutes), `RUN` runs them.
- `SAVE,NAME,P` saves a program to the tape in Polyphase and `SAVE,NAME` in byte mode; `LOAD,NAME,P` loads it in
  Polyphase. Put a blank tape in first (the media tool makes one), and wind it back before loading from it.

## Firmware

`poly88.monitor` (1K, both machines), `poly88.disk1` and `poly88.disk2` (the Poly-8813's, 1K each), `poly88.rom2` and `poly88.rom3` (Tiny BASIC, optional), and `poly88.characters`, the MCM6571,
which is the same ROM as the Aamber Pegasus's.

## Tests

- `src/cores/poly88/tests/poly88_tests.cpp` (local ROMs and tapes): the front panel, Tiny BASIC, a tape listed
  by the monitor, BASIC loaded from its tape by the shelf's script. For the Poly-8813: Exec and BASIC from disk, a program
  saved and loaded again, a state loaded in the middle of reading, and (`[.slow]`) the Confidence Disk.
- `tests/roms/poly88/`: our own monitor and characters; it reports the RAM cards, the board's RAM, the 8251's status
  and the mains' interrupt, shows the block patterns and echoes keys. `disk.asm` stands in for the Poly-8813's
  disk ROMs and `system.asm` for a disk: sectors read, written and read again, the holes' interrupt, the single step.

## Sources

MAME's `poly88.cpp`, `poly88_m.cpp` and `polyvti.cpp` (BSD-3-Clause) for the map, the ports and the picture; the
monitor's own code for what it expects of the tape, and the disk ROMs' for the disk controller; PolyMorphic's *System
Programmer's Guide* and *Confidence Test* manuals.

## Open items

In the issue tracker, under [`core: poly88`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+poly88%22).
