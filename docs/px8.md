# Epson PX-8

The core `px8` (`src/cores/px8`): Epson's CP/M laptop of 1984, the Geneva in the United States.

## Status

Runs, with its tests and a test ROM of our own. Nothing was compared with a real machine.

## The machine

- **Processor:** a CMOS Z80 at 2.4576 MHz (a crystal of 9.8304 MHz). A frame is 40,960 cycles, a sixtieth of a second.
- **Memory:** 64K of RAM. The 32K ROM lies over its lower half until port 00 bit 0 is set.
- **Gate array (GAH40M):** ports 00 to 06. A counter at 614,400 Hz that interrupts as it comes round, the exchange of bytes with the
  uPD7508, and six interrupts with a vector each (IM 2).
- **Serial chip:** an 8251 at ports 0C and 0D for the RS-232 connector, with nothing on it.
- **HD6303** (ports 0E and 0F): commands with parameters and a return code. It has the display, the capsules, the loudspeaker, the
  microcassette and the serial line for printers and disk drives.
- **uPD7508:** the keyboard's scan a hundred times a second, repeats, the clock, the battery voltages, the switches for the country and
  the power.
- **Display:** 480 x 64 dots: 80 x 8 characters of 6 x 8 dots, seven lines spaced apart, or graphics.

Neither helper's program was ever dumped, so their commands are carried out directly, at once. MAME does the same, and its list of
commands is the base. The rest comes from the main ROM of May 1984:

- Command 0C must return 1: the ROM asks until it does, and then has the uPD7508 cut the power.
- Command 12 with 0 changes to the graphics and must clear them: they lie where the text screens were, and nothing else clears them when
  BASIC runs `SCREEN 3`. Command 1A counts lines of dots there: `CLS` fills 56, and the function keys' line stays.
- Command 71 reads the capsules. A 32K image has its halves the other way round, with the directory (`E5 37`) at 4000.
- Command 73 is the tone: a pitch and a length in tenths of a second. The answer comes when it is over.
- Command 64 carries a message to a disk unit, and the answer brings the unit's message.

## Power

**On/Off** (Home) is the slide switch. Off only tells the ROM, which puts things in order and has the power cut; on, it goes on with the
memory as it was. The memory is kept with the machine between sessions, which then starts as with the switch. **Reset** is the reset
button. **Power** takes the batteries out: the RAM and all files on drive A: are lost.

## ROM capsules

Two slots under the machine, the drives B: and C:. `.rom` and `.bin` images of 2K to 32K.

## Disks

With **Disk drives** set to TF-20, the machine has two 5.25" drives as D: and E:, 280K each: 40 tracks, two sides, 16 sectors of 256
bytes. The TF-20 has a processor of its own, which isn't run: its messages are answered on the disk itself. How long it takes is an
estimate (45 ms for a message, 100 ms to find a sector, 15 ms for a step).

## Not there

- The microcassette: its recording format is in the HD6303's undumped program, and no tape images are known. The machine finds no tape.
- The RAM disk unit, the modem and things on the RS-232 connector, the bar code reader and the analogue input.

## Sources

- MAME's `px8.cpp` and `px8_m.cpp` (Curt Coder, Dirk Best).
- F. J. Kraan's pages on the PX-8 and Epson's serial protocol (electrickery.nl).
- The main ROM, disassembled for the points above.

## Open items

In the issue tracker, under [`core: px8`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+px8%22).
