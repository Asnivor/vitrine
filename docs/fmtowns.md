<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Fujitsu FM Towns

The core `fmtowns` (`src/cores/fmtowns`): Fujitsu's CD-ROM multimedia computers of 1989 on, and the Marty console.

**Status.** All four models start from their own ROMs and run TownsOS, MS-DOS and games, with CD audio, PCM and FM sound,
floppies, hard disks, pads, mouse and keyboard. What was played is under [Compatibility](#compatibility), what is missing
under [Open items](#open-items).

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

## Firmware

None of it may be shipped. The files are listed with their SHA-1s in [firmware.md](firmware.md), and each model says which
one it lacks. `fmt_dic.rom` and `fmt_fnt.rom` exist in two versions under one name, so the UX's and HR's are entries of their
own.

CaptainYS has written free replacements for the system ROM. Their licence couldn't be confirmed (Tsugaru's own sources only
link to a page that doesn't answer automated requests), so they aren't bundled. If the page gives a licence that the GPL
accepts, they could be.

## Media

| Slot | What | Files |
|---|---|---|
| 0 | CD | CHD, CUE, ISO, CCD, MDS and the other formats of `storage/optical` |
| 1, 2 | floppy drives (one on the Marty) | D88, D77, HDM, XDF, FDI, plain sectors, HxC MFM, flux |
| 3 | SCSI hard disk (not on the Marty) | HDS, HDD, H0, HDA, RAW: plain sectors |

All of them can be in at once: 4D Boxing runs from its CD and formats a user disk in drive A.

**A hard disk** has to be registered in the machine's CMOS RAM, as on the real one:
1. Make an image of zeros of the size wanted and insert it.
2. Start MS-DOS 3.1, partition the disk with `DISKPAT`, and restart.
3. Start TownsOS. In TownsMENU choose 設定, then ドライブ構成 (drive configuration), and give the hard disk a letter. Restart.

Images of 256 MB and more are read from and written to the file itself.

## Checks

**Tests** (`[fmtowns]`): each model starts from its ROM, MS-DOS answers a typed line, a state replays exactly, a trace changes
nothing, the CD drive's answers, sprites, the video memory's mask, the SCSI registers. The chips have tests of their own in
their folders. Those marked "(local)" need the ROMs in `tests/data/local/firmware/fmtowns`.

**Sound**, measured with each source alone:
- CD audio: After Burner, Raiden and Viewpoint at 1,000 to 2,900 RMS with peaks to 16,000, in stereo, never clipped, no offset.
- PCM: the same games' effects, peaks of 2,600 to 5,300.
- FM: Bubble Bobble and Gorby's Pipeline, about 1,000 RMS, within one cent of A = 440 Hz.

**Speed**, release build, on a machine a third busy with other work; a field is 1/55 to 1/60 second:

| Model | Splatterhouse | After Burner | Viewpoint |
|---|---|---|---|
| `towns` | 115 fields/s | 149 | 92 |
| `ux` | 127 | | |
| `marty` | 162 | | |
| `hr` | 91 | 123 | 90 |

## Compatibility

"Played" means that the program was seen answering its controls, "demo" its own demonstration of play.

| Title | Medium | Models | Seen |
|---|---|---|---|
| After Burner | CD | all four | played |
| Viewpoint | CD | all four | played |
| Splatterhouse | CD | all but HR | played |
| Raiden | CD | towns, marty | played |
| Scavenger 4 | CD | marty | demo |
| Bubble Bobble, Image Fight, Tatsujin Ou, Galaxy Force II, Puyo Puyo, Flashback | CD | marty | played |
| Operation Wolf | CD | marty | demo |
| Super Street Fighter II (sample disc) | CD | hr | played; needs more than 2 MB |
| Zak McKracken, 4D Sports Driving, Lemmings | CD | towns | played |
| Chase H.Q. | CD | towns | played |
| Dungeon Master II | CD | towns | in the dungeon |
| Lemmings 2 | CD | towns, marty | intro, main menu |
| 4D Sports Boxing | CD and floppy | towns | makes its user disk, menus, gym |
| Genocide Square | CD | towns, marty | menu, opening film |
| Branmarker | CD | marty | opening |
| Ultima IV | CD | towns | story, menu |
| Alice 3 | CD | towns | TownsMENU, not started from it |
| Cameltry, Columns, Gorby's Pipeline, Viewpoint (demo disk) | floppy | towns | played; Cameltry with the mouse |
| Misty 2, Dr. Stop, Sweet Angel | floppy | towns | played (text) |
| Quiz Banchou, Traffic Confusion | floppy | towns | menu; the empty map |
| Illusion City, Asuka 120% | floppy | towns | first dialogues |
| Super Daisenryaku, Darwin's Dilemma | floppy | towns | titles |
| Brandish, Cameltry, Columns, Lord Monarch, 2069 A.D., Super Daisenryaku, Dinosaur (original disks, HxC `.mfm`) | floppy | towns | start from their protected disks: an introduction, a title or a demonstration; not played |
| TownsOS 1.1 L20, L30; 2.1 L10, L51 | CD | towns, hr | desktop, folders, settings, command mode |
| MS-DOS 3.1 L36 | floppy | towns | commands; also from the hard disk |
| Wing Commander Armada | CD to hard disk | hr | installs, then warns that it wants an ME, MF, MA or MX; not played |
| Air Warrior, Déjà Vu 2 | CD | towns | ask for a floppy that isn't in the collection |

These floppies don't start a system by themselves, as their loaders say: Air Raider, Battle Fight, Panic Ball 2, Heboris,
Kastalia. *Irium* needs its starter disk. Dream Fight is on a 1.44 MB disk, for the UX and HR.

## Decisions

- **Wait states.** The machines' registers for them (5E0h; 5E2h, 5E6h, 5ECh) are taken as numbers of clocks. How many the
  first models really have isn't known here, and this should be measured on a machine.
- **The clock** starts from the sync setting `clock_start`, never from the host's.
- **The CMOS RAM** starts empty and the system ROM sets it up; it is kept as save data.
- **The serial number** (port 32h) is made up from the model's ID, not from a dumped machine.
- **The Marty's picture** shows in every mode: the console converts them all for its television output.
- **Seeks.** A seek command's first status comes after 3 ms and its end after at least 1/75 second, even to where the head
  is. Both are what Lemmings 2 needs; the drive's own times haven't been measured.
- **Vertical sync's status bit** stays up for longer than the pulse, because programs wait for it once the interrupt that the
  pulse raised has returned.
- **A changed memory map** (ports 404h, 480h, 484h) doesn't empty the processor's TLB: neither does the machine's.
- **The keyboard's Japanese legends** are in English on the on-screen keyboard, whose font has no kana or kanji.

## Open items

- The FM Towns II MX, with its second CRTC and high-resolution modes.
- The serial port, the printer port, MIDI and the modem have nothing at their other end.
- The first models' wait states, the drive's times and the levels of the four sound sources in the mix (MAME's) are not
  measured on a machine.
- TownsMENU 2.1 on the model 1 misses clicks shorter than about 25 fields. Whether the real machine is as slow isn't known.
- D-Return's original disks (HxC `.mfm`) go black after they load, and Fortress says that it is the wrong system; neither
  was looked into. The Legend of Heroes' program disk has no start-up sector, so it needs something else first.
