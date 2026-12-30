# Korvet

Core id `korvet`: the Soviet Union's school computer of 1987, designed at Moscow University and built by several factories.
The PK8020 was the teacher's, with disk drives; the PK8010 the pupils', without.

## 1. Status

Written and run 2026-12-23:
- **Models.** PK8020 and PK8010, with seven ROM sets (2.0, 1.1, CP/M in ROM, Neiva, BK-8T and two of the Kontur).
- **Picture.** 512 x 256 dots in three bit planes and four pages, 64 or 32 x 16 text over it, a look-up table of sixteen
  entries, the border a television shows (536 x 288), 48.86 Hz.
- **Colour writes.** One access writes any colour to any of eight dots, or finds where a colour is.
- **Keyboard**, joystick, speaker, cassette (recording and accelerated loading), two disk drives.
- **Run.** CP/M from its disks, with dozens of games; BASIC 2.0 with its graphics; a program saved to tape and loaded back.
- **Services.** Memory domains, registers, 8080 disassembler, tracer and hooks, on-screen keyboard, media slots, disk
  information, drive lights.

Not there: the classroom's network (its serial chip answers, with nothing on the line), the serial mouse and the printer.

## 2. The hardware as emulated

- **Clocks.** A 20 MHz crystal gives 10 MHz dots and a KR580VM80A at 2.5 MHz. A line has 656 dots and a frame 312 lines.
- **Memory.** Five bits of the system register choose one of 32 maps, which lay 24K of ROM, the keyboard, the registers, the
  devices, the text and the picture over 64K of RAM. The maps are the decoder PLM's; MAME's reconstruction and the table in
  Sergey Erokhin's emulator agree on all 32.
- **Waits.** None are known, so none are made. A programmer's measurement would settle it (open).
- **Timer.** Channel 0 is the speaker and channel 1 the serial clock, both from 2 MHz; channel 2 counts lines.
- **Interrupts.** An 8259: serial 1 and 2, network 3, the picture's end 4, the line counter 5, the disk motor's stop 7.
- **Disks.** A KR1818VG93 (WD1793) and two drives of 80 tracks and two sides, five sectors of 1024 bytes.
- **Tape.** The MSX's format at 1200 and 2400 baud, with a motor relay.

## 3. Firmware

All local only: no permission to redistribute has been found. The ids and SHA-1s are in [firmware.md](firmware.md). ROM 2.0
and the character ROM are required.

## 4. Media

| Slot | Files | |
|---|---|---|
| Tape | `.cas`, `.wav`, `.csw` | `RUN "CAS:"`, then Play; `SAVE "CAS:NAME"` saves |
| Drive A, B | `.kdi` | 819,200 bytes. CP/M starts by itself; type a program's name |

With ROM 2.0, holding F1 at the start goes to the disk, F4 to BASIC and F5 to the network's place.

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `pk8020` | |
| `rom` | sync | 2.0 | |
| `accelerate` | sync | on | Shortens the loader's waiting loops |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |

## 6. Compatibility

- **Disks.** All 38 images here start. MicroDOS of 1986 (`microdos.kdi`, `mdos1_861011.kdi`,
  `mdos1_861115.kdi`) needs ROM 1.1 and stops on the blue test picture with 2.0.
- **Games.** Of 41 programs on two game disks, 40 came to their title, menu or play. `SL` prints "repeat" and stops there.
  Pac-Man and Sokoban (`SOO`) were played into; Saboteur (2025) and Litwr's demonstration also run.

## 7. Sources

MAME's PK8020 driver (BSD-3-Clause), Sergey Erokhin's Korvet emulator (GPL-2.0-or-later) and the sync PLM in
UncleJey/pk8020 (Apache-2.0), as behaviour. The scanned manuals are DjVu files and were not read.

## Open items

In the issue tracker, under [`core: korvet`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+korvet%22).
