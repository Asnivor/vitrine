<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Kaypro

Non-Linear Systems' portable CP/M computers: core id `kaypro`. What they share with the Osborne and the QX-10 is in
`src/cores/cpm/`.

## 1. Status

All four models start their system disks and run real software (2026-12-24). The tests are in
`src/cores/kaypro/tests/`. Looked at by hand:

- **Kaypro II:** CP/M 2.2, WordStar 3.3, Perfect Calc, Blorp! and CP/Mish (2020-07-08). The CP/Mish disk of 2023-12-12
  in TOSEC doesn't start: its BIOS lies 100h bytes below the address that its own boot sector jumps to.
- **Kaypro 4:** the KIV-22 disk and Hibernated.
- **Kaypro 10:** CP/M 2.2F, Ladder, and CP/M put on a new hard disk and started from it. Its CP/M parks the hard
  disk's head after some seconds without a key, and looks for no keys meanwhile (200 ms): the serial chip keeps them.
- **Kaypro 2X:** CP/M 2.2G and Microsoft BASIC.

## 2. The machines

| Model | Year | What it is |
|---|---|---|
| Kaypro II (`kaypro2`) | 1982 | A Z80 at 2.5 MHz, 64K, 80 columns by 24, two single-sided drives of 191K. ROM 81-149C |
| Kaypro 4 (`kaypro4`) | 1983 | The II with double-sided drives of 390K. ROM 81-232 |
| Kaypro 10 (`kaypro10`) | 1983 | 4 MHz, an SY6545 for the screen (80 by 25, with attributes and dot graphics), a 10 MB hard disk and one drive. ROM 81-188 (version 1.9) |
| Kaypro 2X (`kaypro2x`) | 1984 | The board of 1984 with a clock (MM58167) and two double-sided drives. ROM 81-292A |

Left out:
- **The Kaypro 1** (1986), the last one. It has the 2X's board and the universal ROM 81-478, which starts only a disk
  whose first sector carries a checksum: CP/M 2.2U. No copy of that version was found, so it would run nothing.
- **The 4 of 1984, the 4X, the "New 2" and the 2 of 1984**: the 2X's board with other drives or without its clock.
- **The Robie**, with its high-density drives, and the **Plus 88**, with an 8088 board beside the Z80.
- Other makers' ROMs and boards.

Every model has the ROM of the Kaypro 10's keyboard (an 8049).

## 3. The hardware, as emulated

- **Clocks:** the II and 4 run at 2.5 MHz, with 896 dots a line at 13.9776 MHz and 260 lines: 60 Hz. The later boards
  run at 4 MHz; their ROMs set the SY6545 to 107 characters of 8 dots and 426 lines at 18 MHz: 49.4 Hz.
- **Memory:** 64K of RAM. Bit 7 of the system port puts the ROM at &0000 and, on the II and 4, the screen's memory at
  &3000, in place of the first 16K. On the later boards the CPU reaches the screen's memory through the SY6545.
- **The disks:** the CPU moves each byte itself and waits for it with HALT. While it is halted, the WD1793's requests
  are NMIs.
- **The hard disk:** a WD1002 (`src/devices/storage/hard_disk/wd1002/`), with a drive of 306 cylinders, 4 heads and 17
  sectors of 512 bytes. With no image in it the machine gets an error instead of waiting for ever.
- **The keyboard** is a computer of its own: an 8049 that runs its real ROM, and sends the keys at 300 baud. It has the
  machine's only sound, a click and a bell.
- **The picture:** the II and 4 have characters of 7 dots by 10 lines, and bit 7 makes one flash. The later boards have
  characters of 8 by 16, with reverse, dim, flashing and underline; codes &80 to &FF are blocks of 2 by 4 dots.
- **The clock** of the 2X starts at the `clock_start` setting and counts emulated time only.
- **A computer on the serial port** sends the text file in the slot "serial", at the port's speed and with control-Z at its
  end: `PIP CON:=TTY:` shows it, `PIP B:NEW.TXT=TTY:` keeps it. It is on the port that CP/M calls `TTY:`, which on the later
  boards is the serial printer's (their ROM reads 0Ch). It starts a second after the receiver is set up, as the start-up code
  clears that.
- **The printer** is on the parallel port (`LST:=LPT:`) and, on the boards of 1983 and 1984, on the serial printer port too
  (`UL1:`): what is printed goes to a file, as on the other machines. Without
  the `printer` setting the line says busy, and CP/M waits for ever, as it does with nothing plugged in. On the early
  boards bit 3 of the system port is 1 when the printer is *ready* (the ROM at 05EAh waits for a 1), and not when it is
  busy, as MAME has it; the later boards' bit 6 is BUSY itself.

## 4. Controls

The keys by their legends, `Key Pad 0` and so on for the number pad, `Reset` and `Power`. The on-screen keyboard (shape
`kaypro`) has the machine's rows; the II's and 4's number pad is blue.

## 5. Settings

| Setting | Kind | What it does |
|---|---|---|
| `model` | sync | see §2 |
| `printer` | sync | a printer on the parallel and the serial printer port |
| `clock_start` | sync | where the 2X's clock starts |
| `phosphor` | cosmetic | green, white or amber |
| `keyboard_volume` | cosmetic | the click and the bell |

## 6. Media

Two disk drives, or on the 10 one drive and the hard disk. IMD, Teledisk (TD0), DSK and Extended DSK, HFE and SCP; and
CPM, IMG and DSK files that hold the sectors alone (204,800 bytes for the II, 409,600 for two sides). The media tool
lists and changes the files on them.

A `.com` file gets a disk of its own. Put a system disk in drive A and the program in drive B, then type `B:` and its
name.

**The Kaypro 10's hard disk:** make an empty image of 10,653,696 bytes with the media tool ("Hard disk"), put it in, and
start from a Kaypro 10 system disk. The hard disk is then B: copy files to it with PIP, and put CP/M on it with
`PUTSYS`. Take the disk out and press Reset, and the machine starts from the hard disk, which CP/M now calls A and B,
with the disk drive as C. An image with nothing but zeroes in it is taken as a new, formatted drive (E5h throughout),
since CP/M would read zeroes as a directory full of nameless files.

## 7. Firmware

Local only; the SHA-1s are in [firmware.md](firmware.md#kaypro-kaypro). MAME's sets are `kayproii`, `kaypro4`,
`kaypro10`, `kaypro2x` and `kaypro10kbd`.

## 8. References

- MAME `src/mame/kaypro/kaypro.cpp`, `kaypro_m.cpp`, `kaypro_v.cpp` (BSD-3-Clause, Robbbert): the ports and the screen;
  `src/devices/bus/keytronic/kay_kbd.cpp` (BSD-3-Clause, Vas Crabb): the keyboard's wiring. Notices in
  `THIRD-PARTY-NOTICES.md`.
- Western Digital's WD1002 and National's MM58167A data sheets, for the two new shared devices.

## 9. Open items

In the issue tracker, under [`core: kaypro`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+kaypro%22).

## 10. Decisions

- Each model has the ROM it was sold with, and no choice of others.
- The Kaypro 10 is the one of 1983, whose system disks and ROM were both found.
