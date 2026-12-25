<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Ampro Little Board

A CP/M computer of 1984 on a board that is screwed to a 5.25-inch disk drive: core id `ampro`. Any terminal served as its screen
and keyboard. What it shares with the Osborne and the Kaypro is in `src/cores/cpm/`.

## 1. Status

Seen to work with Ampro's own disks (2026-12-25):

- **Little Board/Plus:** BIOS 3.8 with ZCPR3, the system menu, SD, PIP and printing, from a floppy.
- **The hard disk:** Ampro's HFORMAT, HINIT, SYSGEN, SWAP and HGEN, copying files to it, and a start with nothing else fitted.
- **Little Board:** the same system disk with the floppy ROM.
- **Monitor 2.1:** its command table.

## 2. The machine

- A Z80A at 4 MHz with 64K, and 4K of ROM over the first 4K until it is switched out.
- A DART with two serial ports, a CTC that makes their speeds, a WD1772 and a parallel printer port.
- On the Plus, an NCR 5380 for SCSI hard disks.

## 3. The hardware, as emulated

- **The terminal** is on the first serial port at 9600 baud. Ampro's system disk is set up for a TeleVideo.
- **The printer** is on the parallel port, where the system expects it, or on the second serial port.
- **The SCSI number** of the board is 7 (no jumpers), and the hard disk's is 0.
- **The floppy controller** shows that it is busy for 100 microseconds at the least. The ROM looks for that only after 37.

## 4. Setting up a hard disk

The system on Ampro's `SYSTEM1` disk has no SCSI driver, and its HFORMAT then says that the controller isn't responding. The one on
`SOURCE2` has (`SCSI initiator ID = 7`). From that system, with a disk with the tools in drive B:

1. `HFORMAT`: address 0, type 5 (Seagate 225N), interleave 2. A blank image needs it once.
2. `HINIT`: `Y`, then `D` with address 0, type 1, unit 0, then `A` for a partition: drive `F` and its size in K. ESC leaves it.
3. `SYSGEN`: source `A`, destination `F`.
4. `SWAP`: `A` with `F`. ESC leaves it.
5. `HGEN` stores all that on the hard disk, which then starts by itself.

HFORMAT writes every sector: about two minutes for 5M.

## 5. Controls

The terminal's keyboard, `Reset` and `Power`.

## 6. Settings

| Setting | Kind | What it does |
|---|---|---|
| `model` | sync | Little Board/Plus or Little Board |
| `rom` | sync | the board's own ROM, or one of the three |
| `drives` | sync | drives of 40 tracks (400K) or 80 (800K) |
| `terminal` | sync | TeleVideo 920, ADM-3A or VT52 |
| `printer` | sync | on the parallel port, on the second serial port, or none |
| `phosphor` | cosmetic | green, amber or white |
| `bell_volume` | cosmetic | the terminal's bell |

## 7. Media

- **Floppies:** IMD, Teledisk (TD0), DSK and Extended DSK, HFE and SCP, and IMG files of the sectors alone. Ampro's disks of one
  side, two sides and 80 tracks are known to the media tools. A `.com` file gets a disk of its own.
- **Hard disk:** HDD, HDF or an IMG of its sectors.

## 8. Firmware

Local only; the SHA-1s are in [firmware.md](firmware.md#ampro-little-board-ampro). MAME's set is `ampro`.

## 9. References

- MAME `src/mame/ampro/ampro.cpp` (BSD-3-Clause). Notice in `THIRD-PARTY-NOTICES.md`.
- The BIOS 2.18 source and `SCSIBOOT.DOC` on Ampro's own disks.

## 10. Open items

- Drives 3 and 4, a second hard disk and the second serial port for anything but a printer.
- The battery clock that the `SMARTCLK` disk is for.
- Cards (no free photograph was looked for beyond Commons) and test ROMs of our own.
