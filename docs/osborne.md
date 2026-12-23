<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Osborne 1

Osborne Computer Corporation's portable CP/M computer of 1981: core id `osborne`. What it shares with the Kaypro and the
QX-10 is in `src/cores/cpm/`.

## 1. Status

Written on 2026-12-23. **Not built or run yet**: the first build is asked for. What the tests check is in
`src/cores/osborne/tests/`.

## 2. The machine

| Model | What it is |
|---|---|
| Osborne 1 (`osborne1`) | A Z80A at 4 MHz, 64K, 4K of ROM, a 5-inch screen of 52 columns by 24 on a page of 128, two single-sided drives, 100K or 200K a disk |

The ROM's version is a setting (`rom`), because each was sold in the same machine: 1.44 (the default) and 1.43 read
double-density disks; 1.4 goes with the first character set.

**The SCREEN-PAC** (`screen_pac`, and a preset of its own) is Osborne's board that lets the page be shown with 80 or 104
columns. A program asks for it: SETUP on a version 1.4 system disk turns it on.

Left out:
- **The Osborne Executive.** MAME's own driver is marked as not working. See §9.
- **The Nuevo Video board**, another maker's 80 columns: no disk that needs it was found.
- **The Osborne 4 (Vixen)**: a different machine, not looked at.

## 3. The hardware, as emulated

- **Clock:** one crystal of 15.9744 MHz, a quarter of it for the CPU (3.9936 MHz) and half for the dots. A line lasts
  256 CPU cycles and a frame 260 lines: exactly 60 Hz.
- **Memory:** 64K of RAM. In "bank 2" the ROM (&0000), the I/O devices (&2000) and a screen attribute bit (one for each
  character of &F000-&FFFF, on the data bus's bit 7) replace the first 16K and the attributes. An access to ports 0 to 3 changes the
  banks, whatever is written. An interrupt, or the RESET key's NMI, brings the ROM in for the handler: three flip-flops
  count the CPU's opcode fetches, and those are emulated one by one.
- **The devices** are in memory, and each looks at two address bits only. Several may answer at once; the bus then has
  the AND of them. They are the WD1793 (&2100), the keyboard (&2200), a 6821 for the IEEE-488 (&2900), a 6850 for the serial port
  (&2A00), and a second 6821 for the screen and the drives (&2C00).
- **The picture:** 52 columns of 8 dots by 24 rows of 10 lines, taken from anywhere on a page of 128 by 32; the first
  column and row come from the second 6821. Bit 7 of a character underlines it, and the attribute bit dims it.
- **Sound:** the beeper's line is let through in four lines out of each row's ten, which gives 2.4 kHz.
- **Drives:** 40 tracks, one side, 5 ms and more a step. The WD1793's READY is tied.
- **The keyboard** is a matrix that the CPU reads through the address lines. ALPHA LOCK stays down until it is pressed again.

## 4. Controls

`Key 0` to `Key 9`, `Key A` to `Key Z` and the rest by their legends, plus `Reset` (the RESET button, an NMI) and `Power`.
The on-screen keyboard (shape `osborne`) has the machine's rows and its number pad.

## 5. Settings

| Setting | Kind | What it does |
|---|---|---|
| `model` | sync | `osborne1` |
| `rom` | sync | 1.44, 1.43 or 1.4 |
| `screen_pac` | sync | the SCREEN-PAC |
| `phosphor` | cosmetic | green, white or amber |
| `beeper_volume` | cosmetic | 0 to 100 |

## 6. Media

Two disk drives. IMD, Teledisk (TD0), DSK and Extended DSK, HFE and SCP; and CPM, IMG and DSK files that hold the sectors
alone (102,400 bytes in single density, 204,800 in double). The layouts are in
`src/devices/storage/floppy/formats/cpm/`, and the media tool lists and changes the files on such disks.

A `.com` file gets a disk of its own in the drive it is put in. That disk has no system on it, so put a system disk in
drive A and the program in drive B, then type `B:` and its name.

To start: put a system disk in drive A and press Return, as the ROM asks.

A disk the machine wrote to is saved in the kind of file it came in where that file can hold it, else as an Extended
DSK.

## 7. Firmware

Local only; the SHA-1s are in [firmware.md](firmware.md#osborne-osborne). MAME's set is `osborne1`.

## 8. References

- MAME `src/mame/osborne/osborne1.cpp` (BSD-3-Clause, Wilbert Pol and Vas Crabb): the wiring, the flip-flops that switch
  the ROM in, and the keyboard's matrix. Notices in `THIRD-PARTY-NOTICES.md`.
- The ROM itself, read for the way it drives the beeper, the disks and the banks.

## 9. Open items

- **The Osborne Executive** (1982): a Z80 at 4 MHz with 128K, an 80-column 7-inch screen, a loadable character set and
  CP/M Plus. It isn't written. MAME's driver, the only description at hand, is marked as not working. The ROMs
  (`execv12.ud18`, `monrom-rev1.51-12.ud11`) and three system disks (CP/M Plus, CP/M 2.2 and the UCSD p-System) are in
  the local collection.
- The serial port and the IEEE-488 are there for the CPU, with nothing connected. Printing isn't possible, as the
  machine prints through either of them.
- Wait states: none are modelled, as in MAME.

## 10. Decisions

- The ROM's version is a setting and not a model, as the machine is the same.
- A `.com` file becomes a disk of the machine's double-density format, and not a program loaded into memory: CP/M has to
  be running first.
