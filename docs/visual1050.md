<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Visual 1050

A CP/M Plus computer of 1983 from Visual Technology, a maker of terminals: core id `v1050`. What it shares with the
Osborne and the Kaypro is in `src/cores/cpm/`.

## 1. Status

Seen to work with both ROMs and the disks of MAME's software list (2026-12-25): the ROM's self-test, CP/M Plus with BIOS 1.1
and, on a two-sided disk, 2.0, Visual's menu with its function keys, `DIR`, `DATE`, `SHOW`, printing, WordStar, and DR Graph
from drive B. The ROM's diagnostics open when `!` is typed at the start.

## 2. The machine

- **The computer:** a Z80A at 4 MHz with 128K, a WD1793 with two drives of 80 tracks (400K, or 800K with two-sided ones), two
  8251s, an MSM58321 clock, a parallel printer port and an 8214 that puts eight interrupts in order.
- **The display:** a 6502 at 0.96 MHz with a ROM and 32K of its own, and a 6845. It draws every character into a picture of
  640 by 300 dots, and draws lines and boxes on request.

## 3. The hardware, as emulated

- **Between the processors** there are two 8255s in mode 1, port B of each wired to port A of the other. The programs work the
  strobe and the acknowledgement by hand, each on the other's line: the Z80 strobes with port C's bit 7, the 6502 with bit 6.
- **Memory:** two banks of 48K under 16K that are always there. A third setting shows the 16K of the second 64K that lie under
  those. The ROM covers the first 8K for reading.
- **Interrupts:** the vector is F0h and twice the request's number, and the display's, the vertical sync's, the floppy's and
  the keyboard's are 2 to 5. The ROM's own table says so. The order of priority is the 8214's.
- **The disks:** a byte is asked for with an NMI, and the end of a command with an interrupt, both of which the program
  can shut off.
- **The picture:** 100 characters by 320 lines, 60 pictures a second. Two bits beside each byte make it bold or
  blinking; reversed and blank are the whole screen's.
- **The keyboard** has a processor whose ROM isn't dumped. It sends a byte for a key at 600 baud, by MAME's table.
- **The bell** is in the keyboard: a 555 at 1125 Hz, which the 6502 rings with a byte that the Z80 passes on. How long it
  rings is a guess (0.2 s).
- **The printer port's data** is inverted by its drivers.
- **The serial port** has a printer on it: what the 8251A sends is printed. A text file in the "serial" media slot is
  sent as another computer on the cable would send it, at the speed that the 8251A is set to. Type `PIP CON:=AUX:` to see
  it or `PIP B:NEW.TXT=AUX:` to keep it, and put the file in then: what comes before PIP runs goes to a small buffer of
  CP/M's, which loses the rest.

## 4. Controls

The keys by their legends, `Reset` and `Power`. F1 to F12 are on the same keys. HELP is on Home, BREAK on Page Up, NO SCRL on
End and LINE FEED on Insert; F13 to F17 and NUM LOCK are on the on-screen keyboard (shape `v1050`). Its layout wasn't checked with
a photograph.

## 5. Settings

| Setting | Kind | What it does |
|---|---|---|
| `printer` | sync | a printer on the parallel port and one on the serial port |
| `clock_start` | sync | the clock's first moment |
| `phosphor` | cosmetic | green, white or amber |
| `bell_volume` | cosmetic | the keyboard's bell |

## 6. Media

Two disk drives, for IMD, Teledisk (TD0), DSK and Extended DSK, HFE and SCP, and for IMG files of the sectors alone
(ten sectors of 512 bytes, 80 tracks, one side or both in turn). A system disk starts by itself, up to Visual's menu, where F8
leaves for CP/M.

A `.com` file gets a disk of its own. Put a system disk in drive A and the program in drive B, then type `B:` and its name.

## 7. Firmware

Local only; the SHA-1s are in [firmware.md](firmware.md#visual-1050-v1050). MAME's set is `v1050`.

## 8. References

- MAME `src/mame/visual/v1050.cpp`, `v1050_v.cpp` and `v1050kb.cpp` (BSD-3-Clause, Curt Coder). Notices in
  `THIRD-PARTY-NOTICES.md`.
- The listings of its two ROMs, which we disassembled.

## 9. Open items

In the issue tracker, under [`core: v1050`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+v1050%22).
