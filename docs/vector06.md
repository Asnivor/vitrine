# Vector-06C

Core id `vector06`: the home computer Вектор-06Ц, designed in Kishinev by Donat Temirazov and Alexander Sokolov and
made there and in other Soviet works from 1987.

## 1. Status

Built (2026-12-23):
- **One model**, with six boot ROMs.
- **Picture.** Four planes, 256 dots in 16 colours or 512 in 4, a palette of 256 colours, the border and the scroll, all
  drawn at the dot where the program changes them. 624 x 288 dots with the border, 50.08 Hz.
- **Sound.** The KR580VI53's three voices, the beeper, the AY board and a Covox.
- **Memory.** 64K, and two RAM disks of 256K.
- **Media.** Programs straight into memory, tapes (made from program files, WAV, CSW, recording), two disk drives, the RAM
  disk's contents, ROM modules.
- **Joysticks.** The three usual kinds, two players.
- **Services.** Memory domains, registers, disassembler, tracer and hooks, on-screen keyboard, media slots, drive lights.

## 2. The machine

A KR580VM80A (an 8080) at 3 MHz. The first machines had a tape loader of 512 bytes for a ROM; later ones and their owners'
own have 2K or 32K, which also start disks, the RAM disk and ROM modules. The later Vector-06C.02 and the relations with
another ROM (Krista-2, PK-6128C) are left out.

## 3. The hardware as emulated

- **CPU and RAM.** The RAM serves the picture and the CPU by turns, so each machine cycle starts at a multiple of four
  clocks. `XTHL` takes one turn more. This locks a program to the raster, which the demos rely on.
- **Raster.** 768 dots of 12 MHz in a line and 312 lines. The interrupt comes at dot 189 of the first line.
- **When a change shows.** The border 16 dots after its cycle begins, the 512-dot mode 2, the scroll 16, the palette 5
  before, a byte of the picture 8. These are Emu80's measures. The palette register that `OUT &0C` writes is the one
  whose colour the beam is drawing.
- **KR580VI53.** The Soviet 8253 differs from Intel's: a count arrives one clock later, and a control word leaves the
  counter running from its old value in modes 1 and 5. Its clock is 1.5 MHz.
- **RAM disk.** Barkar's: ports &10 and &11 choose the bank for the stack and for windows at &8000, &A000 and &E000.
- **AY board.** Register at &15, data at &14, 1.75 MHz.
- **Disk controller.** A KR1818VG93 (WD1793) at &18 to &1C, two double-sided drives, five sectors of 1024 bytes, up to 82
  tracks.
- **Second 8255.** Joysticks P and USPID, the Covox, and a ROM module's address and data share it. A module that is in
  takes the lines from the others.

## 4. Firmware

Local only; ids, sizes and SHA-1s are in [firmware.md](firmware.md). `vector06.unboot32k` is required.

## 5. Controls

Every key has its real place and both legends. On the host: Ф1 to Ф5 are F1 to F5.

The two reset keys work only with БЛК (`Key Lock`) held: **ВВОД+БЛК** (`Key Load`) starts the boot ROM, **СБР+БЛК**
(`Key Reset`) starts what is in memory. The boot ROM says when it has finished loading; then press СБР+БЛК.

With the 32K ROM a key held through ВВОД+БЛК chooses the source: Ф2 a ROM module, Ф3 the BASIC and Monitor in the ROM.
With none it tries the disk and listens to the tape.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `rom` | sync | `unboot32k` | The boot ROM |
| `ram_disks` | sync | 1 | 0 to 2 |
| `ay`, `ay_wiring` | sync | on, `abc` | The AY board, stereo or mono |
| `covox` | sync | on | |
| `joystick` | sync | `all` | P, S, USPID, all of them or none |
| `accelerate` | sync | on | Shortens the loader's waiting loops |
| `volume`, `ay_volume` | cosmetic | 50, 75 | |

## 7. Media

| Slot | Files | How to start it |
|---|---|---|
| Program | `.rom`, `.r0m`, `.vec` | Nothing to type: it goes into memory once the boot ROM has cleared it, and runs |
| Disk 1, 2 | `.fdd` | Put it in before switching on, or press ВВОД+БЛК; then СБР+БЛК |
| Tape | `.cas`, `.bas` (BASIC); `.rom`, `.r0m`, `.vec` (boot ROM); WAV, CSW | Programs: Play while the boot ROM waits, then СБР+БЛК. BASIC: Ф3 at the start, `CLOAD`, Play |
| RAM disk | `.edd` | 256K, as its emulators save it |
| ROM module | `.bin` up to 32K | Ф2 held through ВВОД+БЛК, then СБР+БЛК |

From the shelf, a disk is started by itself (ВВОД+БЛК, then СБР+БЛК).

**A new RAM disk must be formatted** for disks that use it: hold УС (`Key Ctrl`) for some three seconds after СБР+БЛК.
Without it Game-15 reports a disk error and GT warns that it would erase data.

## 8. Checked with

| Software | From | Result |
|---|---|---|
| The timing programs of the Vector-06js project: BORD2, BRDTESTX | program | The border changes within two dots of the published pictures |
| The same project's timer programs: I8253, I82531, I82532, I8253_BCD, CHKVI53, TST8253 | program | Show the published figures, except that some of I82531's in modes 2, 4 and 5 are one count off |
| Lines, GT | disk | Play |
| Card, CD Pacman, Incubus, Lemmings, Mreversi, Puzznic, RPM, Tet3D, T-Rex, Zoo | disk | Start; looked at, not played through |
| Robocop | disk | Asks for its data disk, which isn't in the set |
| Komrab, OS-T34, OS-T72 | disk | The system's `A>` prompt |
| Game-15 | disk | With the RAM disk formatted: loads for about a minute, then its menu of sound chips and stick, and the puzzle plays. Its music is heard from the timer or the AY, as chosen, and is silent with `ay` off |
| Undefined, Cross Chase | program | The demo's picture; the game's title and instructions |
| The ROM disk of MAME's list | ROM module | Starts |

Speed: about 15 times real time in a release build.

Tests: `[vector06]` (`src/cores/vector06/tests/`): every ROM starts, BASIC, programs, tapes at both speeds, a real
recording, a disk game, a ROM module, the AY and the Covox by a program of the test's own, the border's dots, states and
replay.

## 9. Not done

- **No software that uses the Covox** was found here; only a test's own program has sounded it. The sticks have not been
  tried with a game.
- **SCRLTST2 and VST** were not compared with published pictures.
- **A hard disk**, the printer, and the Vector-06C.02.
- **Which keys** the other boot ROMs look at has not been written down.

## 10. References

- MAME `src/mame/ussr/vector06.cpp` (BSD-3-Clause): ports, keyboard, firmware set.
- The MiSTer core Vector-06C (modified BSD): the RAM disk, the timer's clock and the sticks.
- Emu80 v4 (GPL-3.0-or-later): the raster's measures.
- Test programs and their pictures published with Vector-06js. Its source has no licence and was not read.

No code was taken from any of them.
