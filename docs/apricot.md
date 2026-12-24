# Apricot

Core id `apricot`: ACT's Apricot PC, Xi, F1, F2 and Portable, British business computers of 1983 and 1984. They run
MS-DOS (and CP/M-86) but aren't IBM's machine: a PC's programs that use its hardware don't run.

## 1. Status

Written (2026-12-23); see [dos8088-progress.md](dos8088-progress.md) for what has been checked.

## 2. The machines

| `model` | Year | Processor | Picture | Disks |
|---|---|---|---|---|
| `pc` | 1983 | 8086 at 5 MHz, 8089 | 800 x 400 in one colour | Two 3.5-inch |
| `xi` | 1984 | 8086 at 5 MHz, 8089 | 800 x 400 in one colour | One 3.5-inch, a hard disk |
| `f1` | 1984 | 8086 at 4.67 MHz | 640 x 256 in 4 of 16 colours, 320 x 256 in 16 | One 3.5-inch |
| `f2` | 1984 | 8086 at 4.67 MHz | as the F1's | Two 3.5-inch |
| `portable` | 1984 | 8086 at 5 MHz | 640 x 200, liquid crystal | One 3.5-inch |

**Not offered:** the F10 (its ROM is known, but not the controller of the hard disk it was sold with).

## 3. The hardware as emulated

**PC and Xi**
- **Processors.** The 8089 moves the disks' data. It takes the bus from the 8086 for each of its cycles.
- **Display.** An HD6845S reads 2048 cells at &F0000. Each names a pattern of 16 x 16 dots anywhere in memory, so a
  program draws by changing the patterns.
- **Interrupts.** An 8259. The SIO has no way to ask it for a vector, so a locked read of its port is the acknowledge.
- **Keyboard.** A serial device at 7800 baud, with the clock and the mouse in it. Its display of two lines isn't shown.
- **Xi's hard disk.** A WD1010 with 8K of memory, which the ROM fills or empties up to 16 sectors at a time. Tracks have
  16 sectors of 512 bytes; the disk's label says how many heads there are. With no image in the slot the controller is
  left out, or the ROM would wait for the disk and never try the floppy drive.
- **Error 29** on the start screen means no disk in a drive; **Error 99** a disk for another machine (below).

**F1 and F2** (from ACT's Technical Reference)
- **Display.** Out of the first 256K of memory. A table at &1E00 says where each line starts, and a palette at &E0000
  gives each of 16 numbers a colour. 256 lines at 50 Hz or 200 at 60 Hz. MAME has these two the wrong way round, and
  hides the palette's first colour, which is like any other. In 80 columns a dot's two bits are the palette's address
  lines 3 and 1, and the next dot's are on lines 2 and 0. The start screen is dark on white. A frame here is always 1/50 s, so 200 lines at 60 Hz are
  shown at 50.
- **Waits.** While a line is shown the processor has one memory cycle in 16 dots (40 to a line); otherwise it runs
  freely. Where in the 16 dots its cycle falls isn't known.
- **Disks.** No DMA: the WD2797's data request releases the processor's `WAIT`, and its interrupt is the NMI.
- **Timers and serial lines.** A Z80 CTC and SIO. The program tells them that an interrupt has ended by writing a Z80's
  RETI to port &30.
- **Sound.** The SIO's data line drives the loudspeaker: it repeats a pattern, 01010101 from the ROM, or sends a
  program's own, at a speed the CTC sets and with one of four volumes.
- **Keyboard.** Infra-red, one way, at 3.85 kbit/s: four bytes a key, the last three in a Hamming code. It repeats keys
  itself, 8 or 18 times a second (`Key Repeat Rate` changes it). `Key Time` sends the date and time; the ROM waits ten
  seconds for it before it starts a disk. `Key Set Time`, ten digits on the keypad (HHMMDDMMYY) and any key set the
  clock.

**Portable** (from its ROM, disassembled, and MAME's driver, which doesn't work)
- **Display.** 16K at &E8000, on the lower half of the bus only: every second byte is eight dots, 160 addresses to a
  line. MAME takes whole words. The colour adaptor that ACT sold for a monitor isn't here, and the ROM sees that.
- **Disk.** The WD2797 through an 8237A, whose registers are on the bus's upper half.
- **Voice processor.** An HD63B01 whose ROM has never been read. It answers the ROM's own test and nothing else, so the
  microphone and ACT's voice programs don't work.
- **Keyboard.** The F1's. The codes in its ROM are the same.
- **Sound.** An SN76489 at 2 MHz.

## 4. Media

- **Disks:** Apridisk (`.dsk`), IMD and plain sector images, reading and writing. The label's byte 11 says which ROM a
  disk is for: 1 the PC and Xi, which take no other, 2 the F1, F2 and Portable; 0 is a disk of files.
- **Hard disk (Xi):** a plain image of sectors.

A disk that can start does so when the machine is turned on. The ROM looks at the drives by itself: nothing is typed.

## 5. Firmware

All local only. The ids, sizes and SHA-1s are in [firmware.md](firmware.md). The PC and Xi need Ve009, or Ve007 when it
is chosen; the F1 and F2, and the Portable, need theirs.

Our own test ROMs (`tests/roms/apricot`) need nobody's. `apricot.asm` is the PC's and Xi's, `f1.asm` and `portable.asm` the
others'. They test RAM and the display's memory, show a picture and text, count loops between two interrupts, play tones and show
the keys; the PC's also has the 8089 write a byte and reads the keyboard's clock.

## 6. Not known, or not done

- How long the F1's keyboard waits before it repeats a key; its mouse's messages.
- The RS-232 ports have nothing connected. The printer is always ready, and what is printed is kept.
- The Portable's colour adaptor, voice processor and contrast; what its display and DMA cost the processor.
- The Xi's floppy and hard disk times are typical, not measured.

## 7. Sources

ACT's *Apricot F1 Technical Reference*, Intel's 8089 manual, the ROMs, disassembled, and MAME's `apricot.cpp`,
`apricotf.cpp`, `apricotp.cpp`, `winchester.cpp` and `hle.cpp` (Dirk Best, GPL-2.0-or-later).
