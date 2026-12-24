<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple Lisa and Macintosh XL

The `lisa` core: the first Lisa, the Lisa 2/5, the Lisa 2/10 and the Macintosh XL, which is a 2/10 sold as a Macintosh.

**Status:** all four models start and run real software. What was tried, and what is open, is below.

| Model | Boot ROM | Disk drive | Hard disk | VIAs' clock | Picture |
|---|---|---|---|---|---|
| `1` | H or F | two Twiggy drives, 860K, 5.25-inch | ProFile on the parallel port | 0.51 MHz (E) | 720 x 364 |
| `2-5` | H or F | 400K, on the Lisa 1's controller with an adapter (Lisa Lite) | ProFile on the parallel port | 0.51 MHz (E) | 720 x 364 |
| `2-10` | H or F | 400K, on an IWM | 10 MB, inside | 1.27 MHz | 720 x 364 |
| `xl` | 3A (341-0346/0347) | 400K, or 800K with Sun Remarketing's controller ROM | 10 MB, inside | 1.27 MHz | 608 x 431, square dots |

All have 512 KB, 1 MB or 2 MB of memory.

## Processors

| Chip | Where | What it does | In Vitrine |
|---|---|---|---|
| 68000, 5.09376 MHz | processor board | the computer | Moira (`devices/cpu/m68000`) |
| COP421, 245,760 cycles a second | I/O board | keyboard line, mouse, clock, power switch, NMI key | its ROM, on `devices/cpu/cop400` |
| 8049, 400,000 cycles a second | keyboard | the keys | its ROM, on `devices/cpu/mcs48` |
| 6504, 2 MHz | I/O board | the disk drive | its ROM, on `devices/cpu/m6502`, in `devices/storage/floppy/controllers/lisa_fdc` |

The ProFile's own processor (a Z8) is not run: `devices/storage/hard_disk/profile` answers as it does.

## Memory management

Bits 17 to 23 of an address choose one of 128 segments. Each has an origin (in pages of 512 bytes), a length and a kind:

| Kind | Segment |
|---|---|
| 4, 6 | a stack, read only or read and write: good from its limit up |
| 5, 7 | memory, read only or read and write: good below its limit |
| 9 | the I/O space |
| 15 | the special space: the boot ROM and these registers |
| others | a bus error |

There are four sets (contexts) of them. The supervisor always has the first; two switches choose the user's. A reset
turns on setup mode, in which every address is in the special space unless line 14 is high.

In the special space: 0000-3FFF the boot ROM, 8000 a segment's kind and limit, 8008 its origin. Bit 15 of either
register is the serial number, a bit at a time from the video PROM as the picture is drawn.

## Memory

Two boards, which start where they meet, at 100000, and fill outwards. One of 512 KB is at 100000 to 17FFFF, two are at
080000 to 17FFFF, and 2 MB is at 0 to 1FFFFF. The systems ask the boot ROM where it starts. LisaTest looks for each
board's results by it. States saved before the memory was there (section version 1 and 2) are refused.

## I/O space

| Address | What |
|---|---|
| 0000-BFFF | the three expansion slots, empty |
| C000-C7FF, a byte in each word | the 6504's memory. C181-C1FF is the parameter memory that a battery keeps |
| D241, D243 | SCC control, channels B and A |
| D245, D247 | SCC data |
| D901 + 8n | the parallel port's VIA |
| DD81 + 2n | the VIA beside the COP421 |
| E000-E01F | sixteen switches, thrown by any access: parity tests, context, setup, retrace interrupt, parity interrupt |
| E800 | where the picture is, in 32 KB steps |
| F000 | the address of a parity error, over 32 |
| F801 | status: parity error, retrace, bus timeout (cleared by reading F000), the picture's and the sync's level now |

The I/O board decodes no data strobe, so a byte at the even address beside each of these reaches the same chip.

Interrupts are autovectored: 7 parity error or the NMI key, 6 SCC, 2 the COP421's VIA, 1 the parallel VIA, the disk
controller and the vertical retrace.

The board resets a 68000 that a double bus fault has stopped. "Start Up" in the Office System's last question is one, on
purpose.

The parity test turns the parity over both ways: a byte written so is an error when it is read without the test, and a
sound one is an error when it is read with it. The soft errors' test interrupts as well, though no memory board that has
such errors was sold. LisaTest checks all of it. The picture's own reads aren't checked.

While the disk controller has its memory to itself the 68000 waits for an answer, and gets a bus error after 100 us
(Apple's manual gives 30 to 300).

## Timing

- A crystal of 20.37504 MHz gives the dots; the 68000 has a quarter of it. Every four clocks are one video fetch and
  one place for a memory cycle to start, so an instruction that would start one between waits.
- The raster is a walk through a PROM, a state for each sixteen dots. The Lisa's frame is 21,224 states (379 lines,
  60.00 Hz), the XL's 21,600 (450 lines, 58.96 Hz). The boot ROM and MacWorks read the sync back, so the PROM is played
  and not summarised. The PROM alone would end the frame eight lines sooner; the end also waits for a line of the
  picture's address, chosen because it gives exactly the 379 lines and the 60 Hz of Apple's *Lisa Hardware Manual*
  (1982). The processor board's drawing hasn't been seen, so the XL's length rests on the same rule and isn't confirmed.
- An I/O access takes four clocks more than a memory one, as the address is decoded too late for the 68000 to go on
  without a wait. LisaTest counts how often it can read the status register in a frame, and wants the 2122 times that
  this and a frame of 379 lines give.
- On the Lisa 1 and the 2/5 an access to a VIA waits for the 68000's E clock instead.

## The disk controller

The 68000 leaves an order in the shared memory, and the 6504's ROM does it and interrupts. Everything about the drive
is its program's: finding the disk, seeking, the motor's speed, which it measures and corrects by the drive's
tachometer. See `src/devices/storage/floppy/controllers/lisa_fdc/README.md`.

## The hard disk

The 2/10 and the XL have Apple's Widget inside, on the same connector as the ProFile. Vitrine answers as a ProFile of
the image's size in every model, which all the software takes. A blank one is `media create profile-10`.

## Software

Boot blocks are told by their tag, whose fifth and sixth bytes are AAAA: an image without tags doesn't start, however
right its sectors are. The software list's `macwrkxl` is such an image; `macwrk3` has its tags.

| What | Starts from |
|---|---|
| Lisa Office System 2.0, 3.0, 3.1; Workshop 2.0, 3.0, 3.9 | disk 1, which installs it on the hard disk. Not on the XL, whose picture is narrower than theirs |
| Office System 1.0 | a hard disk with it installed, on a Lisa 1 only: it knows no other disk controller, and stops on a Lisa 2. Its floppies are the Lisa 1's |
| MacWorks | its boot disk, which asks for the Macintosh's system disk after it |
| SCO Xenix 3.0 | its boot disk, and Return at the prompt. It needs a hard disk, which `hdinit` prepares; the other disks are tar archives that it unpacks |
| LisaTest, CPU and burn-in tests | their own disks |

With no hard disk a 3.5-inch disk starts by itself. The Lisa 1 shows the boot ROM's menu, where Command and 1 or 2 mean
the upper or the lower drive; Vitrine types that for a Twiggy disk. With a hard disk attached, Command and a drive's
number just after the click of the loudspeaker choose it instead.

With a blank hard disk the boot ROM stops at error 84, no boot block. Command and 3 opens its list, and there Command
and 2 is the floppy drive on a Lisa 2.

What was tried, on 2026-12-24 unless it says otherwise:

| Model | What | How far it came |
|---|---|---|
| `1` | Office System 1.0 on a ProFile | the desktop; the front switch puts everything away and turns the machine off, and starts it again |
| `1` | its LisaDraw master, a Twiggy disk | shown on that desktop |
| `1` | Pascal Workshop 1.0, disk 1 of 3 | the Office System calls it damaged, repairs it when asked, and then shows it |
| `2-5` | Office System 2.0, Workshop 2.0 | start (an earlier build) |
| `2-10` | Office System 3.1 | installs from its five disks and reaches the desktop (an earlier build) |
| `2-10` | Workshop 3.0 | installs with a hard disk; stopped by hand after its second disk of nine |
| `2-10` | Xenix 3.0 | `hdinit` prepares the hard disk, `pf(0,0)xenix` starts from it, and it asks for its distribution disks, which weren't tried |
| `xl` | MacWorks XL 3.0 | the Finder, with the 400K drive and with the 800K one, both from 400K disks |
| `xl` | its Hard Disk Install | completes, and MacWorks then starts from the hard disk. The System Folder has to be copied there by hand, which wasn't tried: without it, the Macintosh's error 0F0064 |
| `2-10` | LisaTest 3.0 | the diskette drive's, the I/O board's and the memory boards' tests pass; see *Open* for the CPU board's |

A system writes on its disks as it uses them, and knows them by it: when the installer asks for disk 1 again, choose the
one that is already in the drive's queue. A fresh copy of its image isn't the disk that it knows.

## Power, clock and controls

The front button only asks the COP421, which turns the machine on; the system turns it off again when it is pressed
once more, after putting its files away. Vitrine presses it when a machine starts.

| Control | What |
|---|---|
| Drive 1 Button, Drive 2 Button | a Twiggy drive's, which asks the system for the disk; the Sony drives have none |
| Power Switch | the button at the front |
| Reset | the button at the back |
| Power | the plug pulled out and put back |

The COP421's clock starts from the setting *Clock start*. It counts sixteen years from 1980.

## Our own test ROMs

`tests/roms/lisa` stands in for all of the firmware, so that the machine is tested without Apple's. `vitrine-cli test-rom`
runs it on each model.

| File | In place of | What it does |
|---|---|---|
| `main.asm`, with `lisa.asm` and `xl.asm` | the boot ROM | tests the segments' registers and all of the memory without a stack, the processor and its exceptions, the segments' kinds and a user's context, a parity error, both VIAs' timers and interrupts, the retrace, how many memory loops and how many reads of the status register a frame has, the sync and the serial number's bit, the SCC's registers, the disk controller's order and interrupt, the clock, the contrast, the screen's latch and the speaker; then it shows each byte from the keyboard |
| `cop.asm` | the COP421 | the switch, the bytes to the 68000 with their handshake, the order 02 (read the clock) and the keyboard's line |
| `keyboard.asm` | the 8049 | the reset's two bytes and each contact's; its numbers are not Apple's codes, nor is its protocol with the COP421 |
| `disk.asm` | the 6504 on every board | an order in the shared memory and the interrupt |
| `proms.asm` | the video PROMs and the sequencer | the two rasters, made from their timing; the sequencer does nothing |

Not in them: the disk drives and the hard disk, the mouse, the clock as it runs, turning the machine off, and the 800K
drive's controller. The tests with the real firmware have the disks.

## Open

- Pascal Workshop 1.0's disk 1 doesn't start from the drive: the hourglass stays, with a blank hard disk or without.
- The Office System's LisaDraw disk for the Lisa 1 ends in error 10735 when it is started from. It is probably not a
  disk to start from.
- Workshop 3.0 ends in error 10735 without a hard disk; the other set of it, `lworkbs3`, does so with a blank one too.
- The list's `macwrkxl` ends in error 38, as its image has no tags. The first disk of Larix does too; why wasn't looked
  into.
- Office System 3.0's picture is garbled on the XL.
- No 800K disk has been read in the XL's 800K drive: MacWorks XL 3.0 didn't start System 3.0's. Whether the drive or
  this MacWorks is the reason isn't known.
- LisaTest's CPU board test passed its MMU part and failed the video one before I/O accesses had their wait. It has not
  been run since.
- The Lisa's expansion slots are empty: no parallel card, so one hard disk.

## Speed

6,000 frames (100 seconds) of the boot ROM with no disk took 23 s on the Lisa 1, 25 s on the 2/10 and 26 s on the XL,
and 25 s with Office System 1.0 starting: about four times real time. The computer's sixteen threads were all busy with
other work, so an idle one is faster.

## Sources

- Apple, *Lisa Hardware Manual* (1982 and 1983), the *Boot ROM Manual* and the boot ROM's listing (revision H), the
  schematics 050-4033-C and 050-4008-L, the ProFile and Widget manuals (bitsavers.org).
- The I/O board's 6504 source (revision 88) and the disassemblies of the COP421 and the keyboard's ROM by Patrick
  Schäfer.
- MAME's Lisa driver (`THIRD-PARTY-NOTICES.md`).
