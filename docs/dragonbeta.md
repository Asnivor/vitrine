<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Dragon Beta (Dragon 128)

`src/cores/dragonbeta`, core id `dragonbeta`. Dragon Data had this business machine and the Professional (Alpha, a model
of the `dragon` core) in development when it closed in June 1984. It runs OS-9 Level 2 and has no BASIC in ROM.

## Status (2026-12-23)

- OS-9 Level 2 V1.2 starts from Dragon Data's own system disk by itself (in about 48 seconds: the image has each track's sectors in plain order, and OS-9 is ready for the next one only a turn later), asks the time, and runs its commands.
- Text in 40 and 80 columns, the four graphics modes, the beeper, the keyboard, two drives (read and write), a printer.
- **To load anything:** put the system disk in drive 1. At `Time ?` type `84/12/01 10:00:00` and Enter. The game shelf and
  the CLI's `--game` do that. The other disks (C, Pascal, graphics) don't start the machine: put them in drive 2 and use
  `chd /d1`, `dir`, and so on.
- Firmware: `dragonbeta.boot` and `dragonbeta.chars` (docs/firmware.md), both needed, local only.

## The hardware

| Part | How it is modelled |
|---|---|
| Processors | Two 68B09Es at 2 MHz, both at full speed on one bus. The first runs everything. The second moves the disk's bytes: PIA1 PA7 halts it, PIA2 PA7 is its NMI, and the disk controller's DRQ its FIRQ. PIA1 PB1 halts the first. |
| Memory | 128K to 768K. 16 tasks (PIA2 PA0 to PA3) of 16 pages of 4K, at &FE00 to &FE0F. With PIA2 PA6 high the map is off: ROM all over but RAM pages at &0000 and &6000. Pages &FC to &FF are the 16K ROM; &FC00 to &FEFF is always input and output, and &FF00 to &FFFF the ROM's end. |
| Registers | PIA0 &FC20, PIA1 &FC24, a 6551 &FC40, the 6845 &FC80, the colour map &FCA0 to &FCA3 (written only), PIA2 &FCC0, a WD2797 &FCE0 |
| Picture | A 14 MHz dot clock; a character is 16 dots, or 8 (PIA2 PB5). 312 lines, 50.08 Hz. PIA2 port B also has the character set (PB1), two colours (PB2), text (PB3), the colour map in use (PB4), and the text's bank (PB6, PB7). An interlaced screen's fields draw alternate rows of the picture. Text is on the screen one character's time after its address, which the 6845's delay (R8, 80) makes up for. |
| Text | A character and an attribute: flash, underline, ink and paper of eight colours |
| Graphics | 320 x 256 of four colours, 640 x 256 or 320 x 256 of sixteen, 640 x 512 of two or four, by the 6845's registers. A dot's bit 0 is in the first byte, bit 1 in the second. |
| Keyboard | A shift register of 10 bits picks a row, and one of 7 gives its keys, both worked by PIA0 (PB4, PB5, CB2); PB2 says that a key is down |
| Interrupts | The first processor's IRQ: both sides of PIA1 and PIA2, and PIA0's A side. FIRQ: PIA0's B side. PIA2 CA1 is the disk controller's, PIA2 CB2 the vertical sync's, PIA0 CB1 the horizontal sync's. |
| Printer | PIA0: port A the byte, CA2 the strobe, CA1 the acknowledgement |
| Disks | 80 tracks of 16 sectors of 256 bytes, 3.5-inch. |

**The first track is in single density**, with 10 sectors. The boot ROM and OS-9 both read it so. The four dumps that exist
have 16 double-density sectors there, of which OS-9's own count of the disk leaves out 6, and with those as they are the
ROM tries for ever. When such a disk goes in, its first track is written again as it was (`restore_first_track`). A disk
written to is saved as an HFE, which can hold both densities.

## What is known from where

- MAME's driver: the memory map, the PIAs, the keys, the attributes. Its author had the boot ROM and few documents.
- The boot ROM and OS-9's CRTC tables: the dot clock and the screen's shape (MAME guesses at 12.288 MHz).
- Dragon Data's graphics package, whose source is on the graphics disk: the modes and the order of the bits. MAME has a
  different order in the modes of two and of sixteen colours.
- OS-9's device descriptor for `/t1`: the 6551's address, which MAME hasn't found.
- OS-9's printer driver: the printer's handshake.

## Not known, or not done

- How bright the dark colours were; whether there was a monitor of its own (a colour RGB one is drawn).
- What the keyboard looked like. The on-screen one follows the matrix's order; no free photograph of the machine was
  found either, and the Dragon 64's card stands in.
- What turned the drives' motors: they always turn here.
- The mouse on PIA1's port A: its wiring isn't known, and it isn't there.
- The serial port takes what is written and never interrupts, so a program waiting for `/t1` waits.
- Three other ROMs exist (a test ROM and two more); they aren't offered.
