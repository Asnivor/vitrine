# Apricot

Core id `apricot`: ACT's Apricot PC, Xi, F1 and F2, British business computers of 1983 and 1984. They run MS-DOS (and
CP/M-86) but aren't IBM's machine: a PC's programs that use its hardware don't run.

## 1. Status

Written (2026-12-23); see [dos8088-progress.md](dos8088-progress.md) for what has been checked.

## 2. The machines

| `model` | Year | Processor | Picture | Disks |
|---|---|---|---|---|
| `pc` | 1983 | 8086 at 5 MHz, 8089 | 800 x 400 in one colour | Two 3.5-inch |
| `xi` | 1984 | 8086 at 5 MHz, 8089 | 800 x 400 in one colour | One 3.5-inch, a hard disk |
| `f1` | 1984 | 8086 at 4.67 MHz | 640 x 256 in 4 of 16 colours, 320 x 256 in 16 | One 3.5-inch |
| `f2` | 1984 | 8086 at 4.67 MHz | as the F1's | Two 3.5-inch |

**Not offered:** the Portable (its ROMs and its keyboard's haven't been found here, and MAME's doesn't work) and the F10
(its ROM is known, but not the controller of the hard disk it was sold with).

## 3. The hardware as emulated

**PC and Xi**
- **Processors.** The 8089 moves the disks' data. It takes the bus from the 8086 for each of its cycles.
- **Display.** An HD6845S reads 2048 cells at &F0000. Each names a pattern of 16 x 16 dots anywhere in memory, so a
  program draws by changing the patterns.
- **Interrupts.** An 8259. The SIO has no way to ask it for a vector, so a locked read of its port is the acknowledge.
- **Keyboard.** A serial device at 7800 baud, with the clock and the mouse in it. Its display of two lines isn't shown.
- **Xi's hard disk.** A WD1010 with 8K of memory, which the ROM fills or empties up to 16 sectors at a time. Tracks have
  16 sectors of 512 bytes; the disk's label says how many heads there are.

**F1 and F2**
- **Display.** Out of the main memory. A table at &1E00 says where each line starts. The palette has 16 entries at
  &E0000; the first isn't seen, as in MAME.
- **Disks.** No DMA: the WD2797's data request releases the processor's `WAIT`, and its interrupt is the NMI.
- **Timers and serial lines.** A Z80 CTC and SIO. The program tells them that an interrupt has ended by writing a Z80's
  RETI to port &30.
- **Sound.** The SIO's data line drives the loudspeaker: it repeats 01010101 at a speed the CTC sets.
- **Keyboard.** Infra-red, one way. Its codes were read from the ROM: three numbers of four bits a key. `Key Time` sends
  the date and time; the ROM waits ten seconds for it before it starts a disk.

## 4. Media

- **Disks:** Apridisk (`.dsk`), IMD and plain sector images, reading and writing. The label's byte 11 says which ROM a
  disk is for: 1 the PC and Xi, 2 any, 5 the F series.
- **Hard disk (Xi):** a plain image of sectors.

A disk that can start does so when the machine is turned on. The ROM looks at the drives by itself: nothing is typed.

## 5. Firmware

All local only. The ids, sizes and SHA-1s are in [firmware.md](firmware.md). The PC and Xi need Ve009, or Ve007 when it
is chosen; the F1 and F2 need theirs.

## 6. Not known, or not done

- What the F1's display costs its processor; how fast its keyboard sends and repeats; its trackball's messages.
- The RS-232 ports have nothing connected. The printer is always ready, and what is printed is kept.
- The Xi's floppy and hard disk times are typical, not measured.

## 7. Sources

MAME's `apricot.cpp`, `apricotf.cpp`, `winchester.cpp` and `hle.cpp` (Dirk Best, GPL-2.0-or-later), Intel's 8089 manual,
and the ROMs, disassembled.
