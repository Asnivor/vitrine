<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Fujitsu FM Towns

The core `fmtowns` (`src/cores/fmtowns`): Fujitsu's CD-ROM multimedia computers of 1989 on, and the Marty console.

## Models

| Setting | Machine | Processor | Memory as sold (most) | CD | Floppy drives | Notes |
|---|---|---|---|---|---|---|
| `towns` | FM Towns model 1 and 2 (1989) | 80386DX, 16 MHz | 2 MB (6) | 1x | 2 | |
| `ux` | FM Towns II UX (1991) | 80386SX, 16 MHz | 2 MB (10) | 1x | 2 | 24-bit addresses |
| `marty` | FM Towns Marty (1993) | 80386SX, 16 MHz | 2 MB (4) | 1x | 1 | a console: pads only, no SCSI |
| `hr` | FM Towns II HR (1992) | 80486SX, 20 MHz | 4 MB (28) | 2x | 2 | |

The FM Towns II MX (80486DX2, 66 MHz) isn't offered: the processor's emulation doesn't reach 1.5 times real time at that
clock, and its second CRTC (the high-resolution modes) isn't written.

## Sources

- **Tsugaru** by Soji Yamakawa (CaptainYS), github.com/captainys/TOWNSEMU, commit 778cfd6 (BSD-3-Clause). Its author tests
  against real machines and Fujitsu's *FM TOWNS Technical Databook*, whose pages its comments cite. Most of what is below is
  from it, and the files that follow it closely say so in their headers.
- **MAME** `src/mame/fujitsu/fmtowns.cpp`, `fmtowns_v.cpp`, `fm_scsi.cpp`, `src/devices/sound/rf5c68.cpp`,
  `src/devices/machine/msm58321.cpp` (BSD-3-Clause): the 80386SX models' maps, the SCSI registers, the PCM chip, the clock.
- NEC's uPD71071 data sheet, Intel's 8259A and 8253 data sheets, Fujitsu's MB8877A (a WD1793).

## Memory

The 80386DX's map. RAM is from 0 up; FM-R compatible windows lie in the first megabyte.

| Address | What |
|---|---|
| 000C0000-000C7FFF | the FM-R's four planes, a bit a dot (port 404h bit 7 puts RAM here and up to 000EFFFF) |
| 000C8000-000CAFFF | the FM-R's text memory: the first bytes of the sprite memory. Port FF99h puts the 8 by 8 and 8 by 16 characters of the font ROM at CA000 and CB000 |
| 000CFF80-000CFFBF | the FM-R's registers, also as ports FF80h to FFBFh |
| 000D0000-000D9FFF | a 32 KB bank of the dictionary ROM (port 484h), and the CMOS RAM (port 480h bit 0) |
| 000F8000-000FFFFF | the system ROM's last 32 KB (port 480h bit 1 puts RAM here) |
| 80000000-8007FFFF | video memory as two layers of 256 KB, through the write mask (ports 458h, 45Ah) |
| 80100000-8017FFFF | the same memory as one layer: its double words alternate between the two halves |
| 81000000-8101FFFF | sprite memory: 1,024 sprites' indices, patterns and palettes |
| C2000000, C2080000, C2100000, C2180000 | the DOS, dictionary, font and 20-dot font ROMs |
| C2140000 | the CMOS RAM, 8 KB (also the even ports from 3000h) |
| C2200000 | a 4 KB window on the PCM chip's wave memory |
| FFFC0000 | the system ROM, 256 KB |

The 80386SX models put these at A00000 (video), B00000 (one layer), C00000 (sprites), E00000 (DOS), E80000 (dictionary),
F00000 (font), F40000 (CMOS), F80000 (waves) and FC0000 (system). The Marty's DOS ROM is at 600000, and 2 MB of its own ROMs
at 680000. `Board::canonical` turns these into the other map's.

## Devices and interrupts

| Device | Where | Interrupt | DMA |
|---|---|---|---|
| Two 8259As | 00h, 02h, 10h, 12h | | |
| 8253 timers at 307.2 kHz | 40h-46h, 60h | 0 | |
| A second 8253 | 50h-56h | | |
| uPD71071 DMA controllers | A0h-AFh, B0h-BFh | | |
| MSM58321 clock | 70h, 80h | | |
| MB8877A floppy controller | 200h-20Eh | 6 | 0 |
| CRTC, palettes, sprites | 440h-45Bh, FD90h-FDA0h | 11 (vertical sync) | |
| CD-ROM | 4C0h-4C6h | 9 | 3 |
| Pads and mouse | 4D0h, 4D2h, 4D6h | | |
| YM3438, RF5C68, volumes | 4D5h-4F8h | 13 | |
| Keyboard | 600h-604h | 1 | |
| Serial port (8251) | A00h-A08h | 2 | |
| SCSI | C30h, C32h | 8 | 1 |

## How it is built

- **Time** is in ticks of half a nanosecond. The processor runs an instruction at a time and brings the board up to date
  when the next event is due, and before each port or register access. A frame is a field of the CRTC.
- **The picture** (`video`) is drawn a line at a time, and part of a line where a register changes. It is laid out by time:
  each layer lies where its registers put it after the horizontal sync, on a window as wide as a monitor adjusted for the
  machine's standard modes shows. So games in modes with other pixel clocks come out as wide as on the machine.
- **Sprites** draw into the second layer's memory at their own speed, 75 microseconds each, one of two pages at a time.
- **The CD drive** turns at its own speed: a sector passes every 1/75 second (1/150 on the HR) whether the program is ready
  or not. Seeks are estimated from the distance: 0.2 to 1.8 seconds.
- **The hard disk** is the shared `ScsiDisk`, driven by phases, behind Fujitsu's plain registers (`scsi`).
- **Floppy images** are read as the PC-98's are (`read_pc98_disk`): both machines use 1.2 MB disks at 360 rpm, 1.44 MB and
  720 KB ones.

## Decisions

- **Wait states.** The machines' registers for them (5E0h; 5E2h, 5E6h, 5ECh) are taken as numbers of clocks. How many the
  first models really have isn't known here, and this should be measured on a machine.
- **The clock** starts from the sync setting `clock_start`, never from the host's.
- **The CMOS RAM** starts empty and the system ROM sets it up; it is kept as save data.
- **The serial number** (port 32h) is made up from the model's ID, not from a dumped machine.
- **The Marty's picture** shows in every mode: the console converts them all for its television output.
