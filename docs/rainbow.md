<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# DEC Rainbow 100

Core id `rainbow`: Digital's personal computer of 1982. It is a VT100 terminal with two processors that work at the same
time: an 8088 with the screen, the keyboard and the serial ports, and a Z80 with the disks.

## 1. Status

Written 2026-12-26. The tests are in `src/cores/rainbow/tests/`, our own ROM in `tests/roms/rainbow/`.

| Model | ROM | Memory | Hard disk |
|---|---|---|---|
| Rainbow 100 (PC100-A, 1982) | 04.03.11A | 64K to 832K | no |
| Rainbow 100-B (1983, the default) | 05.03 | 128K to 896K | an option |
| Rainbow 190 | 05.05A | 128K to 896K | an option |

All three pass every one of Digital's tests at power-on with their ROMs as they are. (MAME changes two bytes of the
100-A's.)

Tried and working:

- **MS-DOS** 2.01, 2.11 and 3.10b: DIR, CHKDSK, COPY, FORMAT, printing with Ctrl+P.
- **CP/M-86/80** 2.1, whose programs of 8 bits run on the Z80; **Concurrent CP/M-86** 2.5; the **UCSD p-System** IV.13.
- **Venix-86/Rainbow** 2.0, a Unix, starts from its first disk and asks how to divide the hard disk. Installing it wasn't
  finished.
- **The hard disk:** WUTIL 3.2 formats and divides it, `FORMAT E:/S` puts MS-DOS on it, and the machine starts from it.
- **The graphics option:** eleven measured tests of Digital's own diagnostic pass on the 100-B (option present, scroll
  map, FIFO, status, clock, synchronisation, mask, character buffer, memory, registers, logic), and its alignment picture,
  colour bars, scrolling and lines are drawn.
- **Windows 1.03** for the Rainbow, which Digital never sold: the MS-DOS Executive, Notepad, the clock and the clipboard,
  with a Microsoft mouse.

Open:

- The dump of CP/M-86/80 1.1 lacks a sector on tracks 1 and 2 and stops. `rb100dia.td0` has its data on the wrong side.
- WPS, MBASIC-86, Set-Up's saved settings, 132 columns and smooth scrolling have had only a short look or none.
- The extended communications option, the Corvus network and the 8087 aren't built.
- The sound was measured, not listened to.

## 2. Use

- The self-test takes some 25 seconds (15 on the 100-A). Then a menu asks for a drive: **A** to **D**, or **W** for the
  hard disk. A disk that is chosen at the start does this by itself.
- DOS asks for the date and the time: press Return twice.
- The keys of the top row are Alt with the number row, from Hold Screen on the left Alt+1. **Set-Up** is left Alt+3, Help
  and Do right Alt+1 and 2, PF1 to PF4 right Alt+7 to 0. Digital's menus want the arrows and **Do**.
- **Floppy disks** hold 400K: 80 tracks of ten sectors on one side. The two drives share a motor and one head carriage.
- **The hard disk** starts as a file of zeros: 10,027,008 bytes is the 10 MB RD51 (306 cylinders, 4 heads). The others:
  5,013,504 (RD50), 20,152,320 (RD31), 33,554,432 (RD52), 40,304,640 (RD32), 67,108,864 (RD53). FDISK of MS-DOS 3.10
  refuses a disk that WUTIL didn't prepare. In WUTIL: 3 and 3, B, and Resume three times to format it; then 4 to divide it.
- **Windows** wants MS-DOS 3.10, 320K, the graphics option and `Modem port: Microsoft mouse`. On the colour monitor it is
  blue and white, as its notes of 1988 say.

## 3. Hardware

The crystal is 24.0734 MHz: a fifth of it for the 8088, a sixth for the Z80. A line of the picture is 306 clocks of the
video chip, 262 lines a frame. The processors share the first 64K but for 2K that each has to itself, and call each other
by an interrupt with a byte in a mailbox each way.

| 8088 port | What |
|---|---|
| 00 | the mailbox |
| 02 | the modem port's lines. RTS is on when bit 3 is low: the mouse's driver sets it so while it listens |
| 04, 0C | DC011 and DC012, the VT100's video chips |
| 06, 0E | the serial ports' speeds |
| 08 | which options are there |
| 0A | the diagnostic register; bit 2 chooses the graphics option's picture |
| 10, 11 | 8251, the keyboard |
| 40 to 43 | uPD7201, the modem port and the printer |
| 50 to 57 | the graphics option |
| 60 to 69 | the hard disk's WD1010 with its buffer |

**The graphics option** is a uPD7220 with 128K (64K shown at a time), a write buffer, a pattern register, a colour map of
16 entries and a map that scrolls each line by itself. It shows 384 by 240 in 16 colours or 800 by 240 in four. Digital's
test told three things that the Programmer's Guide has otherwise or leaves out:

- The complement mode is an exclusive NOR.
- The background colour takes part in all the modes.
- 28 commands sent 1.7 us apart fill the uPD7220's FIFO. It is given eight of its clocks an entry for that.

**What is taken instead of measured**

- For the printer port's test, which listens to the video signal, only the dark is heard.
- A hard disk's read ends 20 us after the program says that the buffer is empty: the ROM needs more than 15 and at most 26.
- The floppy drives turn 100 ms after their motor starts. MS-DOS wants two index pulses within 528 ms.
- The processors don't wait for each other on the shared memory, nor for its refreshing.
- The mouse pauses 10 ms after each report. The driver takes 13 ms over one and loses what comes meanwhile, so a mouse that
  reports without a pause drifts.

## 4. Sources

- [Digital's manuals on Bitsavers](https://bitsavers.org/pdf/dec/rainbow/): the technical manual's set, and the graphics
  option's Programmer's Guide. Reference only; nothing is copied.
- [MAME's rainbow.cpp](https://github.com/mamedev/mame/blob/master/src/mame/dec/rainbow.cpp) and
  [vtvideo.cpp](https://github.com/mamedev/mame/blob/master/src/mame/dec/vtvideo.cpp), partly ported (see
  `THIRD-PARTY-NOTICES.md`).
- [bsdimp's rainbow100](https://github.com/bsdimp/rainbow100): WUTIL 3.2 and Windows, with its
  [story](https://bsdimp.blogspot.com/2017/05/rainbow-100-windows-10-disks-redux.html).
- [Venix for the Rainbow](https://archive.org/details/dec-rainbow-venix-software).
