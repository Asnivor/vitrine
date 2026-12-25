<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Iskra Delta Partner

A computer of 1983 from Iskra Delta of Ljubljana, for Yugoslav offices and schools: core id `idpartner`. These are its models of
1987 with a graphics card. What they share with the Osborne and the Kaypro is in `src/cores/cpm/`.

## 1. Status

Seen to work with the ROMs and the hard disk that Matej Horvat preserved (2026-12-25):

- **WF/G:** CP/M Plus from the hard disk, the menus, the set-up screen, Turbo Pascal 3, Logo with its turtle, the
  drawing programs Vigred and Idris, printing, and formatting and writing a floppy.
- **2F/G:** its ROM starts, tests the memory and says `NO SYSTEM ON DISK` for a blank one. No system floppy for it has
  been found.

## 2. The machine

- A Z80A at 4 MHz with 128K in two banks, of which the top 16K are shared, and 2K of ROM under them until it is
  switched out.
- Two SIOs, a PIO, a CTC, a Z80 DMA, a uPD765A and an MM58167 clock with a battery.
- The graphics card: an SCN2674 for text with 26 rows of 80 or 132 characters, and an EF9367 for 1024 by 512 or 256 dots.
- A Xebec S1410 with a hard disk of 10M on a card of its own (WF/G).

## 3. The hardware, as emulated

- **The picture** is the text's and the graphics' together. Both have 312 lines of 64 microseconds.
- **The hard disk's image** is of 256-byte sectors, 32 to a track, 4 heads and 306 cylinders.
- **The floppies** have 73 cylinders of two sides with 18 sectors of 256 bytes. The drives have no ready line, so the controller
  finds them always ready.
- **The clock's battery** also keeps the terminal's settings. A new machine's are 80 columns, ANSI codes, Yugoslav
  letters and a QWERTZ keyboard.
- **The keyboard** is at 300 baud. Its two beeps are commands from the computer. Their pitch (2 kHz) and lengths and the
  keys' repeat (after half a second, 15 a second) are guesses.

## 4. Controls

The keys by their legends, `Reset` and `Power`. The host's keys go by position where the keyboard is Slovenian: Y and Z are
exchanged, and Š, Đ, Č, Ć and Ž are where a Slovenian PC has them. PF1 to PF4 are on F1 to F4, SET UP on F5, LF on F6, BRK on
Pause and SCH on Scroll Lock.

SET UP opens the machine's own settings at any time: tabulators, terminal and keyboard, screen, and saving them. WordStar on the
hard disk was installed for another terminal type than the menus use.

## 5. Settings

| Setting | Kind | What it does |
|---|---|---|
| `model` | sync | Partner WF/G (hard disk and a floppy drive) or 2F/G (two floppy drives) |
| `printer` | sync | a printer on the serial port for one, or none |
| `clock_start` | sync | the date and time the clock starts at |
| `phosphor` | cosmetic | green, amber or white |
| `beeper_volume` | cosmetic | the keyboard's beeper and clicks |

## 6. Media

- **Floppies:** IMD, Teledisk (TD0), DSK and Extended DSK, HFE and SCP, and IMG files of the sectors alone (672,768 bytes). A `.com`
  file gets a disk of its own.
- **Hard disk:** HDD, CHD, or an IMG of its sectors. It starts by itself.

On the WF/G the hard disk is drive A and the floppy B.

## 7. Firmware

Local only; the SHA-1s are in [firmware.md](firmware.md#iskra-delta-partner-idpartner). MAME's sets are `partnerwfg` and
`partner1fg`.

## 8. References

- MAME `src/mame/iskradelta/idpartner.cpp` and `src/devices/bus/idpartner/` (BSD-3-Clause). Notices in
  `THIRD-PARTY-NOTICES.md`.
- [Matej Horvat's pages](https://matejhorvat.si/en/slocomp/delta/partner/index.htm): the user's manual, the test department's papers, the
  ROM with comments and the hard disk.
- The data sheets of the SCN2674 and the EF9367, and Xebec's S1410 manual.

## 9. Open items

- The first Partner of 1984, whose screen is a serial terminal's, and the 1F/G.
- The mouse and the keyboard's own lamps other than Caps Lock.
- A drawn front, a card (no free photograph was found) and test ROMs of our own.
