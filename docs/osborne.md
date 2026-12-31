<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Osborne 1, Executive and Vixen

Osborne Computer Corporation's portable CP/M computers of 1981 to 1984: core id `osborne`. What it shares with the
Kaypro and the QX-10 is in `src/cores/cpm/`.

## 1. Status

All three models start their system disks and run real software (2026-12-24). The tests are in `src/cores/osborne/tests/`.
Looked at by hand:

- **Osborne 1:** CP/M 2.2 from single and double-density disks, WordStar, Microsoft BASIC, Cross Chase and Hibernated.
  Osborne's own diagnostic disk (X2.04) passes its memory and parallel port tests, and its drive test (format, move,
  write and read, seek) finds no error in either density; its serial test waits for a plug that isn't there.
- **Executive:** CP/M Plus, the UCSD p-System (its first screen) and Blorp!.
- **Vixen** (2026-12-25): CP/M 2.2, the menu of its system disk 1.2, and from it WordStar and SuperCalc2.

Letters typed while a disk is being read can be lost: on the Executive, `STORY` typed one second after `B:` arrived as
`ORY`. Whether the real machine loses as many hasn't been compared. Typed scripts should wait for the prompt.

## 2. The machine

| Model | What it is |
|---|---|
| Osborne 1 (`osborne1`) | A Z80A at 4 MHz, 64K, 4K of ROM, a 5-inch screen of 52 columns by 24 on a page of 128, two single-sided drives, 100K or 200K a disk |
| Osborne Executive (`executive`) | A Z80A at 4 MHz, 128K, 8K of ROM, a 7-inch amber screen of 80 columns by 24, two half-height single-sided drives, for CP/M Plus |
| Osborne 4 Vixen (`vixen`) | A Z80A at 4 MHz, 64K, 4K of ROM, a 7-inch amber screen of 80 columns by 26, two half-height drives of 400K, for CP/M 2.2 |

The Osborne 1's ROM version is a setting (`rom`), because each was sold in the same machine: 1.44 (the default) and 1.43
read double-density disks; 1.4 goes with the first character set.

**The SCREEN-PAC** (`screen_pac`, and a preset of its own) is Osborne's board that lets the page be shown with 80 or 104
columns. A program asks for it: SETUP on a version 1.4 system disk turns it on.

Left out:
- **The Nuevo Video board**, another maker's 80 columns: no disk that needs it was found.
- **The Vixen's hard disk**: no ROM, driver or description of it was found.

## 3. The hardware, as emulated

### The Osborne 1

- **Clock:** one crystal of 15.9744 MHz, a quarter of it for the CPU (3.9936 MHz) and half for the dots. A line lasts
  256 CPU cycles and a frame 260 lines: exactly 60 Hz.
- **Memory:** 64K of RAM. In "bank 2" the ROM (&0000), the I/O devices (&2000) and a screen attribute bit (one for each
  character of &F000-&FFFF, on the data bus's bit 7) replace the first 16K and the attributes. An access to ports 0 to 3
  changes the banks, whatever is written. An interrupt, or the RESET key's NMI, brings the ROM in for the handler: three
  flip-flops count the CPU's opcode fetches, and those are emulated one by one.
- **The devices** are in memory, and each looks at two address bits only. Several may answer at once; the bus then has
  the AND of them. They are the WD1793 (&2100), the keyboard (&2200), a 6821 for the IEEE-488 (&2900), a 6850 for the
  serial port (&2A00), and a second 6821 for the screen and the drives (&2C00).
- **The picture:** 52 columns of 8 dots by 24 rows of 10 lines, taken from anywhere on a page of 128 by 32; the first
  column and row come from the second 6821. Bit 7 of a character underlines it, and the attribute bit dims it.
- **Printing.** A printer is on the serial port (`STAT LST:=CRT:`, whatever the name says) and a parallel one on the IEEE-488
  port (`LPT:`: port A has the byte upside down, port B bit 5 the strobe). `UL1:` is a printer that speaks IEEE-488, which
  nothing here does: CP/M waits for it.
- **Sound:** the beeper's line is let through in four lines out of each row's ten, which gives 2.4 kHz.
- **Drives:** 40 tracks, one side, 5 ms and more a step. The WD1793's READY is tied. A disk turns on for a quarter of a
  second (an estimate) after its drive is let go: the Executive's ROM lets go of it for some microseconds, several times
  a second, to see whether the other drive's disk was changed.
- **The keyboard** is a matrix that the CPU reads through the address lines. ALPHA LOCK stays down until it is pressed
  again.

### The Executive

MAME's driver is marked as not working, so the ROM was read beside it.

- **Clock:** one crystal of 23.9616 MHz, a sixth of it for the CPU and half for the dots. A line lasts 256 CPU cycles
  and a frame 260 lines: 60 Hz.
- **Memory:** port A of the first 6821 (ports &00-&03) banks it. Bit 7 puts the ROM at &0000 and 8K of RAM of its own at
  &2000; bit 6 puts the screen at &C000; bit 0 chooses the second 64K. &F000-&FFFF is always the first bank's. A reset
  leaves the port's lines high, which brings the ROM in.
- **The picture:** 80 characters by 24 rows of 10 lines, a row every 128 bytes. The attributes are 4K further on: bright
  (bit 7), underlined (6), flashing (5), the second character set (4). A read of a character latches its attribute, and
  a write of a character writes the latch. Bit 7 of a character inverts it.
- **The characters** are in 4K of RAM that is written through the ROM: two sets of 128.
- **The devices:** the 6821 also has the drives (port B: density, the two drives), the speaker's line and the frame's
  interrupt; an 8253 (&04) clocks the serial ports; the MB8877 is at &08, the SIO at &0C, the 6821 of the IEEE-488 or
  Centronics port at &10, the keyboard (chosen by the high half of the address) at &14, and a counter of frames at &18,
  which is the machine's only clock.
- **Interrupts:** mode 2. The SIO gives its vector; anything else reads &FE.
- **Printing** works through the Centronics port and through the serial printer port: whatever is sent is the host's.

### The Vixen

- **Clock:** as the Executive's, with frames of 270 lines, as the PROM that makes the picture's timing has them: 57.8 Hz.
- **Memory:** 64K of RAM, whose last 4K are the screen's. An opcode fetched there comes from the ROM instead, and the
  CPU's reads of data follow its last fetch: a program in the ROM reads the ROM, and one in RAM the screen. A write
  goes to the screen always. The CPU starts at &F000.
- **The picture:** 80 characters by 26 rows of 10 lines, a row every 128 bytes, and one brightness. Bit 7 of a character
  makes it inverse; or a program has 256 characters, and one bit makes the whole screen inverse.
- **The devices:** the FD1797 (ports &00-&03), which chooses the side by itself; the command and status port (&04) with the
  frame's and the floppy's interrupts; an 8155 (&08, &0C) for the keyboard, the drives, the character set and the
  beeper; a second one (&20, &28) for the IEEE-488 port and the clock and interrupts of the serial port, an 8251 (&30).
- **Sound:** a tone of 1560 Hz, a pulse for each row of characters.
- **Interrupts:** the bus reads &FE.
- **Printing** works through the serial port. Nothing is on the IEEE-488 port, and its two interrupts aren't modelled.

## 4. Controls

All have these keys: `Key 0` to `Key 9`, `Key A` to `Key Z` and the rest by their legends, plus `Reset`
(the RESET button: an NMI on the Osborne 1, a reset on the others) and `Power`. The on-screen keyboard (shape
`osborne`) has the machine's rows and its number pad. The Vixen has `Key Del`, `Key Left Brace` and `Key Func` too, and
no pad; where those three keys sit is a guess, as no usable photograph was found.

## 5. Settings

| Setting | Kind | What it does |
|---|---|---|
| `model` | sync | `osborne1`, `executive` or `vixen` |
| `rom` | sync | 1.44, 1.43 or 1.4 (the Osborne 1) |
| `screen_pac` | sync | the SCREEN-PAC (the Osborne 1) |
| `phosphor` | cosmetic | the machine's own (green, or the others' amber), green, white or amber |
| `beeper_volume` | cosmetic | 0 to 100 |

## 6. Media

Two disk drives. IMD, Teledisk (TD0), DSK and Extended DSK, HFE and SCP; and CPM, IMG and DSK files that hold the
sectors alone (102,400 bytes in single density, 204,800 in double, and 409,600 on the Vixen's two sides). The layouts are in
`src/devices/storage/floppy/formats/cpm/`, and the media tool lists and changes the files on such disks.

A `.com` file gets a disk of its own in the drive it is put in. That disk has no system on it, so put a system disk in
drive A and the program in drive B, then type `B:` and its name.

To start: put a system disk in drive A and press Return, as the ROM asks.

A disk the machine wrote to is saved in the kind of file it came in where that file can hold it, else as an Extended
DSK.

## 7. Firmware

Local only; the SHA-1s are in [firmware.md](firmware.md#osborne-osborne). MAME's sets are `osborne1`, `osbexec` and `vixen`.
The Executive needs only `osborne.executive`, and the Vixen `osborne.vixen` and `osborne.vixen.font`.

## 8. References

- MAME `src/mame/osborne/osborne1.cpp` (BSD-3-Clause, Wilbert Pol and Vas Crabb): the wiring, the flip-flops that switch
  the ROM in, and the keyboard's matrix. Notices in `THIRD-PARTY-NOTICES.md`.
- MAME `src/mame/osborne/osbexec.cpp` (BSD-3-Clause, Wilbert Pol): the Executive's wiring.
- MAME `src/mame/osborne/vixen.cpp` (BSD-3-Clause, Curt Coder and Robbbert): the Vixen's wiring and keyboard.
- The ROMs themselves, read for the way it drives the beeper, the disks and the banks.

## 9. Open items

In the issue tracker, under [`core: osborne`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+osborne%22).

## 10. Decisions

- The ROM's version is a setting and not a model, as the machine is the same.
- A `.com` file becomes a formatted disk, and not a program loaded into memory: CP/M has to be running first. On the
  Osborne 1 the disk is single density, as the CP/M of a machine without the double-density board reads no other
  ("Bdos Err On B: Bad Sector"); a program of more than 90K gets a double-density one. The Executive's is double
  density.
