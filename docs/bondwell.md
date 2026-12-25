<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Bondwell 2, 12 and 14

Bondwell's portable computers for CP/M: core id `bondwell`. The 12 (1984) and the 14 (1985) are cases with an amber 9-inch
tube and two drives; the 2 (1985) is a laptop. What they share with the Osborne and the Kaypro is in `src/cores/cpm/`.

## 1. Status

Seen to work (2026-12-25), with MAME's software lists:

- **12:** its own tests pass, CP/M 2.2 starts, and `SETUP`, `DIR` and printing work. `SPEECH` turns typed words into sound:
  measured to look like speech, not listened to.
- **14:** its own tests pass with all 128K, CP/M Plus starts, and WordStar 3.30 runs. Its programs want its disk to be the
  default drive: type `B:` first.
- **2:** both versions of the ROM, CP/M 2.2 with its menu, printing, and WordStar.

After its tests every model waits for a key before it reads drive A, as the real ones do. Vitrine presses it.

## 2. The 12 and the 14

A Z80A at 4 MHz, 64K or 128K, 4K of ROM, a 6845 with 80 columns by 25, two drives of 180K (12) or 360K (14), two serial
ports, a parallel one, and an 8-bit converter for speech.

- **The disks:** a uPD765A without DMA, whose drives are units 1 and 2. The ROM waits for each byte by the chip's INT pin,
  which without DMA rises for every one; `Upd765::int_line()` gives it.
- **Seeks that don't move:** the ROM and the BIOS seek before every sector, and a sector follows closely behind the last. So
  a seek to where the head already is ends at once, without the time that a head needs to settle.
- **The printer:** its ready line is the PIA's PA0, and high means ready: the BIOS waits for that. MAME has busy there,
  with which nothing prints.
- **The keyboard:** an AY-5-3600 encoder that shifts its code out one bit at a time.
- **Speech:** the program sends samples to the converter. There is no other sound but the beep.

## 3. The 2

A Z80 at 4 MHz, 64K, 4K of ROM, 16K for the picture, an LCD of 640 by 200 dots and one 3.5-inch drive of 360K inside; a
second one can be connected.

- **Memory:** the lower 32K shows one of eight banks, chosen by the 8255: RAM, the picture's memory, or the ROM. The others
  are for a card, and are empty.
- **The LCD:** an MSM6255 (`src/devices/video/msm6255/`), drawn 60 times a second. The rate of the real one isn't known. A
  dot is on or off at once: the panel's slow fading isn't modelled.
- **The disk:** a WD2797. Its byte requests wake the halted CPU with an NMI, and its command's end is the interrupt.
- **The motor:** the second and third channels of the 8253 turn it off after a while.
- **The printer:** the ready line is high for ready here too. The ROM sends the port two bytes at every start, and a
  printer that is switched on together with the computer is still busy then, so ours takes nothing for three seconds.
- It has no loudspeaker.

## 4. Controls

The keys by their legends, `Reset` and `Power`. The on-screen keyboards (shapes `bondwell` and `bondwell2`) follow the
matrices, and weren't checked with a photograph.

## 5. Settings

| Setting | Kind | What it does |
|---|---|---|
| `model` | sync | `bw2`, `bw12` or `bw14` |
| `rom` | sync | the 2's ROM: 2.0 or 1.2 |
| `characters` | sync | the character ROM of the 12 and 14: international or German |
| `printer` | sync | a printer on the parallel port, or none |
| `phosphor` | cosmetic | the tube of the 12 and 14 |
| `sound_volume` | cosmetic | the 12 and 14 |

## 6. Media

Two disk drives, for IMD, CopyQM (CQM), Teledisk (TD0), DSK and Extended DSK, HFE and SCP, and for IMG files of the sectors
alone, in the machine's own order: 18 sectors of 256 bytes a track, 40 tracks on one side (12), 40 on two (14), or 80 on one
(2).

A `.com` file gets a disk of its own. Put a system disk in drive A and the program in drive B, then type `B:` and its name.

## 7. Firmware

Local only; the SHA-1s are in [firmware.md](firmware.md#bondwell-2-12-and-14-bondwell). MAME's sets are `bw2`, `bw12` and
`bw14`.

## 8. References

- MAME `src/mame/bondwell/bw12.cpp`, `bw2.cpp`, `src/devices/machine/kb3600.cpp`, `src/devices/video/msm6255.cpp`
  (BSD-3-Clause, Curt Coder). Notices in `THIRD-PARTY-NOTICES.md`.
- The ROMs and the BIOS, followed instruction by instruction where they and MAME differ.

## 9. Open items

- Nothing is on the serial ports, nor in the 2's expansion slot (memory cards of up to 512K, a modem).
- Drawn fronts, cards (no free photographs were found) and test ROMs of our own.
- The 2's service manual exists and wasn't read: it may give the LCD's rate.

## 10. Decisions

- The 14 is the first choice: it runs both kinds of CP/M. The 2 is a model of the same core, though its board is another.
