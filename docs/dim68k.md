# Micro Craft Dimension 68000

**Status (2026-12-27): works, without the processor cards.** The ROM welcomes and loads CP/M-68K 1.24 from its disk
to `A>` with its status line; `DIR`, `REN` and `STAT` work and a renamed file is in the written disk image; UniBasic
runs from the disk and its colour demonstration draws sixteen bars. The keyboard runs its own 8048 and types,
with the function keys (F1 gives `DIR A:`) and repeating keys. About 12 times real time. Our own test ROM passes with
its digests pinned. Its bitmap graphics work in
colour and in black and white. Not there: the three processor cards and with them the Apple, Z80 and IBM programs. No card: no free photograph was looked for with success.

## The machine

Micro Craft Corporation (Dallas), 1983: a 68000 at 7.16 MHz, 256K of RAM or more, a 6845 with text of 40 or 80 columns
and colour graphics, two 5.25-inch drives of 400K, a detached keyboard in the IBM PC's layout, and six slots for
"emulator" cards with a processor each (a 6512 for the Apple II's programs, a Z80 for CP/M-80's, an 8086 for the IBM
PC's). Its own system is CP/M-68K. One model, `dim68k`, **without the cards**.

## What was found (2026-12-27)

- ROMs (MAME's `dim68k` set): the boot ROM's two halves (`mc104`, `mc103e`), the character ROM (`mc105e`), and the
  small PROMs of the board and of the three cards (`mc101`, `mc102`, `mc106` to `mc113`). The cards' own processors'
  programs are not in the set: the cards are run from the 68000's side by programs on the "emulator" disks. The
  keyboard's 8048 program and its EPROM are in a set of their own (`dim68k_kbd`).
- Disks (MAME's list, nine titles, all IMD of 40 tracks, two sides, ten sectors of 512 bytes numbered from 0):
  CP/M-68K 1.02, 1.03, 1.04, 1.21 and 1.24 (system, utilities, assembler, C, emulator disks), the burn-in test, Fortran
  68K, the IBM program copier and the IBM emulator.
- MAME's driver is marked not working. It has the memory map, text and colour blocks, the uPD765, the DUART and the
  keyboard (by its 8048), and no interrupt wired to the 68000. It lacks the high resolution graphics, the cards, the
  "emulator trap" at `FFD400`, the printer and the video reset.
- CP/M-68K itself needs no card (the lists say so only of the emulator disks), so the machine can reach a booted
  system: it is built.

## The hardware as emulated

| Address | What |
|---|---|
| `000000` | RAM. After a reset the first 64K has the ROM and the devices, until `DC00` is touched |
| `FF0000` | the ROM, 8K |
| `FF2000` | 24K of RAM for graphics (kept, not shown) |
| `FF8001`, `FF8003` | 6845 address and data; `FF8005` the picture's high address byte; `FF8009` the video control |
| `FFC401` | MC68681: channel A the keyboard, B the serial port, the output pins the printer's data |
| `FFC800` | the speaker, moved by any access |
| `FFD000` | bit 7 low while the uPD765 asks; `FFD001` its status, `FFD003` its data |
| `FFD005` | the drives' register: bit 0 the motors, bit 5 terminal count |
| `FFD801` | the printer's strobe |
| `FFDC00` | takes the ROM out of the first 64K |

- **The picture** is drawn a frame at once from the main memory at the 6845's address: text from the character ROM (a
  character with bit 7 set reversed), or, when the video control's bit 7 is 0, a bitmap of 640 or 320 x 240 dots.
  A byte is eight dots, and the lines of a row (four at the most) are 16K apart. With bit 0 set the dots make a
  television's colours: four dots at 14 MHz are one wave of the colour carrier, so a byte can hold two blocks of sixteen
  colours, the left one first, as the ROM's plotting routine writes them. The colour stops at the address in the 6845's
  cursor registers, for lines of white text below a picture. The registers draw no cursor: the ROM reverses a character.
  279 lines of 448 processor cycles: 57.3 pictures a second, as the ROM sets the 6845.
- **The keyboard** (`keyboard.h`) is the machine's own 84 keys in their rows, with its 8048 running its own program
  at 4.752 MHz and the EPROM of codes beside it: eleven rows of eight keys, the row latched by the PROG strobe, the
  codes sent from port 2's bit 5 at 300 baud, eight bits and a parity bit that the DUART doesn't look at. The function
  keys are on Alt and a digit on the PC's keyboard.
  Port 2's low half, which the program reads once for the board's options, reads 6: bit 3 low for 300 baud (high, it
  sends at 9,600 by a loop of its own, and every key came out as FF), bit 2 high for the EPROM's codes (low, it uses a
  table of its own in which RETRN is 0D, which the computer's ROM shows as a 2), bit 1 high for keys that repeat. Which
  way the real board's pins are tied isn't documented; these are the ones with which the computer's ROM and CP/M
  make sense of the keys.
- **No interrupt reaches the 68000**, as in MAME: the ROM keeps the DUART's mask at 0 and polls.

Decisions and assumptions:

- Addresses with nothing read FF; no bus errors.
- **The terminal count waits for the byte that is ready.** The ROM waits for a sector's last byte, pulses the count in
  the drives' register and only then takes the byte (`FF0D54`; the write loop the same at `FF0D88`). The count is
  given to the controller after that byte, or the byte would be lost: every sector's last byte read FF, and the
  loader fell over an odd address in what it had loaded.
- **The drives have 80 tracks and the system steps twice** for each of a disk's 40: the loader seeks to cylinder 8 to
  read the disk's cylinder 4 (seen at the ROM's seek, `FF0CC8`). `DiskMechanism::two_steps_for_40_tracks`.
- The drives' register: bit 0 is taken as the motors (the ROM sets it to read and clears it when done, `FF0EAE`);
  MAME reads the bits otherwise.
- The cards, the emulator trap, the interlaced modes and the game port are not there.

## References

- MAME `src/mame/microcraft/dim68k.cpp` (BSD-3-Clause, R. Belmont), `licenses/MAME-dim68k-BSD-3-Clause.txt`.
- The boot ROM, read as a program.
- Micro Craft, *Dimension 68000 System Reference Manual*, version 0.00, 1983 (Bitsavers): the video registers on page
  E-4 to E-6, the ROM's functions and its table for the 6845 in appendix F.

## Firmware

| Id | File | SHA-1 |
|---|---|---|
| `dim68k.boot_high` | `mc104.bin`, 4096 | `43e15d9ebe1c9c1bf1bcfc1be3899a49e6748200` |
| `dim68k.boot_low` | `mc103e.bin`, 4096 | `5c4bb79ad22def721a22eb63dd05e0391c8082be` |
| `dim68k.chargen` | `mc105e.bin`, 4096 | `844bfa579293d7c3442fcbfa21bda75fff930394` |
| `dim68k.keyboard` | `20-08048-399.bin`, 1024, the keyboard's 8048 | `a0a356e355b4df6c9565d186e2c878a6302de1b8` |
| `dim68k.keyboard_table` | `mc114_rev-a.bin`, 4096, the keyboard's codes | `d1e87c8ccd17e4e2249fe89f13111ec881b7ebae` |

## Controls and settings

The keyboard's 84 keys ("Key A", "Key F1", "Pad 7", "Key Return"...), Reset and Power. Sync settings: `model`, `ram` (256K to 2M). Settings: `volume`.

## Media

`disk1`, `disk2`: 400K disks as `.imd`, `.td0`, `.dsk` or plain sectors (`.img`); a written disk is kept as `.img`. A
CP/M-68K system disk in the first drive starts by itself.

## Tests

`src/cores/dim68k/tests/dim68k_tests.cpp` (`[dim68k]`, local firmware and disks): the ROM's welcome; CP/M-68K's banner,
a typed `DIR *.SUB`, a rename and the written image; UniBasic and the colour demonstration, and ROSE's 640 dots in white (by the colours
in the picture); a replay from a state. Our own test ROM, `tests/roms/dim68k/` (512K with four keys, 256K, 2M), with
a keyboard program of our own for the 8048; the DUART's tests (`[mc68681]`).

Looked at: the test ROM's pictures; CP/M's banner and status line; a directory of the whole disk, `STAT A:` and F1's
`DIR A:`; UniBasic's menu; the sixteen bars of "standard color numbers".

The nine titles, each disk tried:

- CP/M-68K 1.03, 1.21 and 1.24 start, as do the emulator disks of 1.04 and 1.21, whose own emulators need the cards. Of 1.02
  only the utilities are here; they, and the utilities, assembler and C disks of 1.21 and 1.24, were read in the second drive.
- The burn-in test draws the Dimension's name in colours in UniBasic, then goes round its tests, the character set among them.
- Fortran 68K compiles its own example without an error.
- The IBM program copier starts CP/M and shows its manual.
- The IBM emulator starts CP/M and says "8086 Emulation Card not installed".

## Using it

A CP/M-68K system disk in the first drive starts by itself. `BASIC` starts UniBasic; `RUN COLORDEM.BAS` there (in
capitals: Caps Lock) is Micro Craft's demonstration. `COLPAL.BAS`, `LOGO.BAS` and `ROSE.BAS` draw in dots. The function keys are Alt and a digit.

## Open items

In the issue tracker, under [`core: dim68k`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+dim68k%22).
