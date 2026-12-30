# Compucolor II

Core id `compucolor`: the Compucolor II of Intelligent Systems Corporation, of 1977: an 8080 with colour graphics, BASIC and a
disk drive in the case of a television.

## 1. Status

Working: BASIC, the File Control System and the disks run with both ROMs. What is here:
- **Models.** The machine with either version of its ROM, and 8K, 16K or 32K of RAM.
- **Picture.** 64 x 32 characters in eight colours, single or double height, blinking, and blocks of 2 x 4 in each cell.
- **Keyboard.** All the deluxe keyboard's keys, in its rows.
- **Disks.** The drives' signal goes straight to the serial port, as in the machine. Reading and writing, two drives.
- **Services.** Memory domains, registers, 8080 disassembler, tracer and hooks, on-screen keyboard, drive activity.

The machine has no sound.

## 2. The machines

| `model` | ROM | Drive's stepper |
|---|---|---|
| `v879` | V8.79, the last | Four windings |
| `v678` | V6.78 | Three windings; the ROM also reads the picture's timing PROM |

The Model 3 had 8K, the Model 4 16K and the Model 5 32K: setting `ram`.

## 3. The hardware as emulated

- **Clock.** 17.9712 MHz. The 8080 takes a ninth, 1.9968 MHz, and the dots a half. A line has 124 of the CPU's clocks and a
  frame 268 lines, as the ROM sets the CRT 5027: 60.1 Hz.
- **Memory.** ROM to &3FFF, the screen at &6000 and again at &7000, RAM from &8000.
- **Screen.** Two bytes a character: the code, whose top bit makes it two rows high, then the colours, blinking and a bit that
  makes the code eight blocks.
- **TMS5501.** The keyboard's lines, the drives' steppers and motors, the timers, and the serial port that takes the disk's
  bits at 76,800 baud, eight times the fastest rate in its data sheet.
- **CRT 5027.** The picture's size, the cursor and the first row, for scrolling.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in [firmware.md](firmware.md).

## 5. Controls

"Key ..." buttons carry the keyboard's legends. On the host, AUTO is PageDown, ESC Insert, BREAK End, REPEAT PageUp, ERASE PAGE
Delete, HOME Home, `^` is `=`, `_` is `` ` ``, `@` is `[` and `[` the left Alt. The function keys, CPU RESET and the colour and
command keys have no key of their own: they are on the on-screen keyboard, and any key can be given to them. Then `Reset` and
`Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `v879` | |
| `ram` | sync | `32` | K of RAM: 8, 16 or 32 |
| `characters` | sync | `graphics` | `lower` is the ROM with lower case in place of the graphics |

## 7. Media

| Slot | Files |
|---|---|
| Disk drive CD0, Disk drive CD1 | `.ccvf` (Compucolor Virtual Floppy) |

The machine starts in BASIC, which asks how much RAM it may use: Return is all of it.
- **A disk with a menu:** Return, then AUTO, which runs its program MENU. The shelf does so.
- **By hand:** ESC D enters the File Control System, `DIR` lists the disk, `RUN NAME` runs a `.PRG` file. ESC E goes back to
  BASIC, where `LOAD "NAME"` and `RUN` do the same for a `.BAS` file.
- **A new disk:** `INI CD0:NAME 10` in the File Control System, where 10 is the number of blocks for the directory.

The media tool lists a disk's files with their versions and load addresses.

## 8. Checked with

With both ROMs: the start, a directory, a disk initialized and *Space Invaders*. With V8.79 the menus of some twenty disks,
and in play or at their first question *Air Raid*, *Asteroids*, *Backgammon*, *Blackjack*, *Chess*, *Galaxian*, *Lunar
Lander*, *Othello*, *Shark*, *Solitaire*, *Star Trek* and *Swarms*. A BASIC program was saved, loaded and run.

Speed: 28 times the machine's.

The reading of a disk's files was tried outside Vitrine on the 266 images of MAME's software list: 249 have no bad sector,
and the rest are damaged or have data in another form.

Tests: `[compucolor]` (`src/cores/compucolor/tests/`), those marked "(local)" with the firmware: the drive's stepping,
reading and writing, BASIC, a disk's directory, a disk written, states and replay; `[tms5501]`, `[crt5027]` and `[ccvf]`.

The order of the blocks within a cell is confirmed by the lines and shapes that these programs draw.

Our own test ROM, `tests/roms/compucolor/`, runs without anyone's firmware (`[testrom]`):
the RAM, the screen's colours and both character ROMs, the TMS5501's timers and serial port, the keyboard.

## 9. Open items

In the issue tracker, under [`core: compucolor`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+compucolor%22).

## 10. References

- MAME `src/mame/isc/compucolor.cpp`, `src/devices/bus/compucolor/floppy.cpp`, `src/devices/machine/tms5501.cpp` and
  `src/lib/formats/ccvf_dsk.cpp` (BSD-3-Clause, Curt Coder): the wiring, the keyboard, the TMS5501 and the disk format.
- The two ROMs: the File Control System's commands and messages. The disks of MAME's software list: the directory.
