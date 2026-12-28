<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple Macintosh

The `mac` core: the first Macintoshes, built round one 68000 and a handful of chips that software drives directly, and
the first in colour, with a 68020 or 68030. The later ones are in [their own part](#the-colour-macintoshes), and so are
[the two portable ones](#the-portable-and-the-powerbook-100) and [the Quadra 700](#the-quadra-700), with a 68040.

**Status:** all these seven models start to the Finder from floppy, the ones from the Plus on from a SCSI hard disk too. Typing,
the mouse, sound, writing to disk and original protected disks work. What is missing is under
[Left out](#left-out).

| Model | RAM | ROM | Drives | Keyboard | SCSI |
|---|---|---|---|---|---|
| `128k` | 128 KB | 64 KB, first | 400K | M0110 | no |
| `512k` | 512 KB | 64 KB, second | 400K | M0110 | no |
| `512ke` | 512 KB | 128 KB | 800K | M0110 | no |
| `plus` | 1, 2, 2.5 or 4 MB | 128 KB (three revisions) | 800K | M0110A | yes |
| `se` | 1, 2, 2.5 or 4 MB | 256 KB | two 800K, both inside | M0116 (Desktop Bus) | yes |
| `sefdhd` | 1, 2, 2.5 or 4 MB | 256 KB | two 1.44 MB SuperDrives, both inside | M0116 | yes |
| `classic` | 1, 2, 2.5 or 4 MB | 512 KB, half of it a disk | one 1.44 MB SuperDrive inside, one outside | M0116 | yes |

## Memory map

| Address | What |
|---|---|
| 000000-3FFFFF | RAM, repeated; the ROM while the overlay is on (from reset until the ROM turns it off) |
| 400000-4FFFFF | ROM. On the Plus only where A17 is low, by which its own program knows that the board has SCSI |
| 580000-5FFFFF | Plus: the NCR 5380. The register is A4-A6; A9 makes the access a DMA transfer |
| 600000-7FFFFF | RAM, for use while the overlay is on |
| 800000-9FFFFF | SCC, reads (even addresses). A1 is the channel (1: A), A2 data or control |
| A00000-BFFFFF | SCC, writes (odd addresses) |
| C00000-DFFFFF | IWM (odd addresses). The address is A9-A12 |
| E80000-EFFFFF | VIA (even addresses). The register is A9-A12 |

At the end of RAM are the screen (its end less 5900 hex, or D900 for the other) and the sound buffer (less 300, or
5F00).

### The SE's map

| Address | What |
|---|---|
| 000000-3FFFFF | RAM; the ROM while the overlay is on |
| 400000-4FFFFF | ROM. The first access here, or a write to RAM, ends the overlay |
| 580000-5FFFFF | NCR 5380. A9 makes the access a DMA transfer that waits for the chip, with a bus error if it is kept too long |
| 900000-9FFFFF | SCC, reads |
| B00000-BFFFFF | SCC, writes |
| D00000-DFFFFF | IWM |
| E80000-EFFFFF | VIA |

The SE FDHD (sold in the SE's case, later as the SE SuperDrive) is the same with a SWIM and SuperDrives. So is the
Classic, whose ROM knows it by port A's bit 3 being low. The second half of that ROM is a disk with System 6.0.3:
**hold Command, Option, X and O from the start, or from a reset**, and the machine starts from it (Left Ctrl, Left Alt,
X and O on the PC's keyboard).

There is one sound buffer. PA4 chooses between the drives inside and the port outside (nothing is offered there), PB3
is the Desktop Bus transceiver's /INT, PB4 and PB5 its state, PB6 the mask of the SCSI interrupt.

## Timing

- The crystal is 15.6672 MHz. The CPU runs at half that, 7.8336 MHz; the VIA from the CPU's E clock, a tenth of it.
- A line is 352 CPU clocks, 256 of them picture. A frame is 370 lines: 28 of blanking, then 342. That is 130,240
  clocks, 60.147 Hz.
- **Memory is shared.** While picture is being shown the processor has four clocks of every eight for RAM. An access
  that comes in the video's turn waits for the next. The last four clocks of every line, blank ones too, fetch the
  sound word. The ROM is never held up.
- **The SE** fetches its picture two words at a time, in one of every four 68000 cycles; the other three are the
  processor's. That is Apple's 3.22 MB a second, where the older boards have 2.56.
- An access to the VIA waits for the E clock (10 to 19 clocks in all).
- Interrupts: the VIA at level 1, the SCC at 2, the programmer's switch at 4.

## The chips

| Chip | Where | Notes |
|---|---|---|
| 68000 | Moira | Precise timing, address and bus errors. TAS writes back only on the SE: the others' boards have no such cycle |
| 6522 VIA | `devices/io/via6522` | With its shift register clocked by the keyboard on CB1 |
| Z8530 SCC | `devices/io/z8530` | The mouse's X1 and Y1 are its DCD inputs |
| IWM | `devices/storage/floppy/controllers/iwm` | |
| Sony drives | `devices/storage/floppy/drives/sony35` | |
| 343-0040, 343-0042 clock | `devices/rtc/macrtc` | Parameter RAM is save data. The clock starts at `rtc_start`, never the host's time |
| NCR 5380 | `devices/storage/scsi/ncr5380` | Its interrupt isn't connected on a Plus. On an SE it joins the VIA's |
| Desktop Bus | `devices/io/adb` | SE: the transceiver by what it does (its own ROM isn't to hand), the mouse and keyboard |
| Keyboard | `cores/mac/keyboard` | Before the SE. Each runs its own microcontroller's ROM (`devices/cpu/mcs48`) |

### Keyboard

Two wires: a clock, which the keyboard always drives, and data. The Macintosh asks by pulling data low. The M0110's
8021 and the M0110A's 8048 run their own programs, so the timings, the self test and the key rollover are theirs.
The M0110's watchdog is there too.

The 64 KB ROMs don't know an M0110A: with System 1.1 on a 128K or 512K nothing it types arrives, and with a disk of a later
system it does. So the models before the Plus start with an M0110.

The SE's M0116 is on the Desktop Bus with the mouse: the 6522's shift register, under the transceiver's clock.

### Mouse

(Before the SE.) Each axis has two wheels' worth of contacts. One interrupts through the SCC; the VIA then reads the other to learn the
direction. A count at most every ten lines, as a hand could move it.

### Sound

Once a line a byte of the sound buffer loads a counter, whose output is a pulse: low for 255 less the byte in clocks,
then high to the end of the 352. The VIA's PB7 holds it low, and T1 can turn PB7 over by itself, which is the
square-wave driver. The core puts those edges, at their own clocks, through `devices/sound/synth`, then the board's
filters: a 4.9 kHz Sallen-Key low-pass and the amplifier's 3.6 kHz. Three VIA lines switch resistors for the volume.

### Drive speed

The sound word's other byte is a pulse for the 400K drive's motor. The system's program spreads a speed over ten of
them; the core adds a hundred, which gives the speed exactly, and sets the drive when it has seen a new one twice.
The ROM then measures the tachometer, as it does on the real machine. The 800K drives set their own speed.

## Media

| Slot | Takes |
|---|---|
| `drive_a`, `drive_b` | `.dc42`, `.image` (DiskCopy 4.2), `.dsk`, `.img` (raw 400K, 800K; 720K and 1.44 MB in a SuperDrive), `.moof`, `.a2r` (Applesauce flux) |
| `hard_disk` (Plus and later) | `.hda`, `.img`: a whole SCSI disk with its driver and partition map, at ID 0 |
| `cdrom` (Plus and later) | `.iso`, `.toast`, `.cdr` (2048 or 2352 bytes a sector), `.cue` with its files, `.chd`: a disc in an AppleCD 150 at ID 3 |

A disk leaves the drive when the Macintosh ejects it, as on the machine: there is no button. The host's eject is the
paperclip, and the system won't have been told.

`.dc42`, `.image`, `.dsk` and `.img` disks and hard disks are written back in their own format. A `.moof` or `.a2r` is an original
and stays write-protected, as its file says.

A CD needs Apple's CD-ROM extension in the system that starts the Macintosh, and appears on the desktop when it is put in.
A Quadra 700 also starts from a system CD on its own. The drive is Apple's of the time, at single speed: a system on a CD
takes four minutes to start, as it did. The Macintosh sends the disc out by the Trash, *Eject Disk* or *Restart*. Its sound
is added to the machine's own; on the earlier models it came out of the drive.

Tried: *System 7.5.3* (starts the Quadra; mounts under System 7.5 on the Quadra and the LC II) and *Myst* (on the LC II
from its CD, as far as the book that begins the game, once its program and files are on the hard disk, as it asks). One hard disk's set of extensions, the *Marathon*
demo's, runs out of stack when a startable CD is in at power-on; two others with the same CD don't.

A blank hard disk image (any size a SCSI disk may have; 20 MB was used here) is initialised by Apple HD SC Setup, on
the *Utilities* and *System Tools* disks.

## Controls and settings

- **Keyboard:** the PC's letters, digits and signs in their own places. Command is Left Ctrl and Option is Left Alt;
  the M0116's Control is Right Ctrl. **Mouse** with its one button; **Reset** and **Interrupt**, the programmer's switch.
- **Sync settings:** the model; the memory, from the Plus on; the Plus's ROM revision; the keyboard, before the SE; the
  second drive; the clock's starting time.

## Firmware

None may be distributed: each is Apple's. Local files are in `tests/data/local/firmware/mac/`. The colour
models' are listed in [firmware.md](firmware.md).

| File | SHA-1 | For |
|---|---|---|
| 342-0220-a.u6d | 2590ff4af5ac0361babdf0dc5da18e2eecad454a | 128K, high bytes |
| 342-0221-a.u8d | 8507932a854bd28196a17785c8b1851cb53eaf64 | 128K, low bytes |
| 342-0220-b.u6d | 101ca6570f5a273e400d1a8bc63e15ee0e94153e | 512K, high |
| 342-0221-b.u8d | 575586109e876cffa4a4d472cb38771aa21b70cb | 512K, low |
| macse.rom | 58532b7d0d49659fd5228ac334a1b094f0241968 | SE |
| be06e171.rom | d3670a90273d12e53d86d1228c068cb660b8c9d1 | SE FDHD |
| 341-0813\_\_=c=1983-90\_apple\_\_japan\_\_910d\_d.27c4096\_be.ue1 | ccd10904ddc0fb6a1d216b2e9effd5ec6cf5a83d | Classic |
| 342-0341-c.u6d | 41317614ac71eb94941e9952f6ea37407e21ffff | 512Ke and Plus, third revision, high |
| 342-0342-b.u8d | 72f658c02bae265e8845899582575fb7c784ee87 | the same, low |
| 342-0341-b.u6d | bf43fa4f5a3dcbbac20f1fe1deedee0895454379 | second revision, high |
| 342-0341-a.u6d | be780580033d914b5035d60b5ebbd66bd1d28a9b | first revision, high |
| 342-0342-a.u8d | 679f529fbfc05f9cc98924c53457d2996dfcb1a7 | first and second revisions, low |
| ip8021h_2173.bin | 32a3b58afb445a8675b12a4de3aec2fa00c99222 | M0110 keyboard |
| 341-0332-a.bin | a80404a122d74721cda13b285c412057c2c78bd7 | M0110A keyboard |

## Software tried

The originals are `.moof` images of the disks as sold, protection included. All 123 titles of the local set of originals
were started on a Plus for 60 seconds each and their pictures looked at; the nine that did not start by themselves are
not startup disks, and eight of them were opened from the second drive (Fontographer only as far as its disk's window). These went further:

| Title | Disk | Model | Result |
|---|---|---|---|
| Airborne! | original | 512K | In play |
| Lode Runner | original | 512K | In play |
| Dark Castle | original | 512K, SE | The Great Hall on the 512K; its title on the SE |
| Rogue | original | 512K | In play, typed at |
| Arkanoid | original | Plus, SE | In play on the Plus; the new game's box on the SE |
| Shufflepuck Cafe | original, second drive | Plus | In play |
| Oids 1.4 | original with a flux track, second drive | Plus | Its title |
| Deja Vu II | original, second drive | Plus | In play |
| The Pawn | original, second drive | Plus | At its prompt |
| Tesserae | original, second drive | Plus | Its title and menu |
| Microsoft Excel 1.00 | original, second drive | Plus | A worksheet, a cell chosen |
| Q-Sheet | original, second drive | Plus | Its windows |
| Rambo | original, second drive | Plus | Its first question |
| Temple of Apshai Trilogy, Winter Games, Transylvania, Shadowgate, Falcon, SimCity 1.2 | original | Plus | Title or first picture |
| System 1.1, 3.0, 6.0.3 | sectors | 128K and 512K; 512Ke; Plus and SE | The Finder: windows, menus, renaming, ejecting; copying to a hard disk with 6.0.3 on the Plus |
| System 6.0.8 | 1.44 MB sectors | SE FDHD, Classic | The Finder |
| Apple HD SC Setup 2.0 | sectors | Plus, SE | Initialises a blank disk |

MacPaint and MacWrite are not in the local sets, so they are untried. So are the System versions 2, 3.2, 4, 5 and 7.

## The colour Macintoshes

| Model | Processor | RAM | Picture | Drives | ROM |
|---|---|---|---|---|---|
| `ii` | 68020, 68881, 15.7 MHz | 1 to 8 MB | a NuBus card: 8*24 or the first, "Toby" | two 800K (IWM) | 256 KB, two revisions |
| `iix` | 68030, 68882, 15.7 MHz | 1 to 128 MB | the same cards | two SuperDrives (SWIM) | 256 KB, "97221136" |
| `iicx` | the same | the same | the same | the same | the same |
| `se30` | the same | the same | 512 x 342, black and white, from its own 64 KB | the same | the same, and 8 KB for the picture |
| `iici` | 68030, 68882, 25 MHz | 1 to 128 MB | the RBV: 1 to 8 bits a pixel, from RAM | the same | 512 KB |
| `lc` | 68020, 15.7 MHz, 16-bit bus | 2 to 10 MB | the V8: 1 to 16 bits a pixel, from 512 KB of its own | the same | 512 KB |
| `lc2` | 68030, the same bus | 4 to 10 MB | the same | the same | 512 KB |

They are three boards in the code, over `cores/mac/board.h`: `colour_mac.cpp` (the II family and the IIci) and
`lc_mac.cpp`. Each has its own copy of Moira.

### Their memory maps

The II family and the IIci, in 32 bits:

| Address | What |
|---|---|
| 00000000-3FFFFFFF | RAM; the ROM while the overlay is on. The second bank starts where VIA2's PA6 and PA7 say, or at 64 MB on the IIci |
| 40000000-4FFFFFFF | ROM |
| 50000000 | VIA1. Then each 8 KB: VIA2, SCC, SCSI with its handshake; at 50010000 SCSI, its handshake again, the sound chip, IWM or SWIM; and on the IIci the palette (50024000) and the pseudo-VIA (50026000) |
| Fs000000 | NuBus slot *s*. An empty one is a bus error. The card is in slot 9; the SE/30's picture is slot E |

On the II a chip in the 68851's socket translates 24-bit addresses to these, when VIA2's PB3 is low. The 68030s' own
MMU does it on the others.

The LC and LC II (the V8 decodes 24 bits and bit 31):

| Address | What |
|---|---|
| 000000-7FFFFF | the SIMMs, then the board's own RAM |
| 800000-9FFFFF | the board's first 2 MB, always |
| A00000-AFFFFF | ROM. The first access ends the overlay |
| E00000, FE000000 | the expansion slot: empty, a bus error |
| F00000 | VIA1; F04000 SCC; F06000, F12000 SCSI with its handshake; F10000 SCSI; F14000 sound; F16000 SWIM; F24000 Ariel; F26000 the pseudo-VIA |
| F40000-FBFFFF | the picture, 1024 bytes to a line |

### Their chips

| Chip | Where | Notes |
|---|---|---|
| 68020, 68030, 68881, 68882 | Moira | Run an instruction at a time; the bus's waits are estimates. Its caches and the 68030's MMU are on |
| Apple Sound Chip | `devices/sound/asc` | Four waveforms, or two FIFOs. The V8 has one FIFO |
| NuBus, display cards | `devices/bus/nubus`, `devices/video/toby`, `devices/video/mdc824` | With Apple's own declaration ROMs |
| SWIM, SuperDrive | `devices/storage/floppy/controllers/swim`, `drives/sony35` | |
| Egret | `devices/io/egret` | LC, LC II. Apple's own program on its 68HC05 (`devices/cpu/m68hc05`); keyboard and mouse on the wire |
| Pseudo-VIA, Ariel, DFAC | `devices/io/pseudovia`, `devices/video/ariel`, `devices/sound/dfac` | |

The IIci's processor runs at 25 MHz and its chips by the 15.67 MHz clock; the core counts time in the latter.

## The Portable and the PowerBook 100

| Model | RAM | ROM | Drives | Picture |
|---|---|---|---|---|
| `portable` | 1 to 5 or 9 MB | 256 KB, "93ca3846" | one or two 1.44 MB SuperDrives inside | 640 x 400 LCD |
| `pb100` | 2, 4, 6 or 8 MB | 256 KB, "96645f9c" | one SuperDrive outside | the same, lit from behind |

A 68000 at 15.6672 MHz, a SCSI hard disk, the Mac II's sound chip, and one more microcontroller for power, clock, parameter
RAM, keyboard and trackball (`devices/io/mac_pmu`), with Apple's program in it. The code is `portable_mac.cpp`, over
`cores/mac/board.h`, with its own copy of Moira.

| Address | What |
|---|---|
| 000000-8FFFFF | RAM; the ROM while the overlay is on. One wait state on the Portable, none on the PowerBook |
| 900000-9FFFFF | ROM, two wait states. The first access ends the overlay |
| F60000 | SWIM |
| F70000 | VIA |
| F90000 | NCR 5380; with A9, its handshake |
| FA8000 | the picture, 32 KB: 80 bytes to a line |
| FB0000 | Apple Sound Chip |
| FC0200 | what machine it is. Bit 3 low means no slots for memory cards |
| FD0000 | SCC |
| FE0000 | the processor's speed: full, or idle, with 64 wait states |

- **Bit 3 of FC0200** has to be low: with it high the ROM looks for a disk on a memory card, finds the ROM's own echo, and
  the Finder says "This disk is unreadable". MAME has it high below 6 MB. The PowerBook's high byte is ADh, which
  System 7.5 looks for.
- **Sleep** (the Finder's Special menu) blanks the panel and stops the processor; any key wakes it, with the time right.
  **Shut Down** switches the machine off, and a key switches it on.
- System 7.1 calls the PowerBook 100 by its name, System 7.0 calls both "Macintosh Portable". System 6.0.8 starts on
  both. A "Minimum" installation made on another model says itself that it can't.
- **Not known, and taken:** the picture's frame (407 lines at the pixel's own clock), the panels' colours, the
  programmer's switch at level 7, and that the PowerBook's drive is the second of the pair.
- **Left out:** the modem slot, the PowerBook as another Macintosh's SCSI disk, the battery running down, the panel's
  slow response.

## The Quadra 700

`q700`: a 25 MHz 68040 with its own mathematics unit and MMU, 4 to 68 MB of RAM (20 as standard here), a 1 MB ROM
("420dbff3"), a SuperDrive inside and one outside, a SCSI hard disk behind a 53C96, sound at 44.1 kHz and a picture of up
to 1152 x 870, or 640 x 480 in millions of colours. The code is `quadra_mac.cpp`, over `cores/mac/board.h`, with its own
copy of Moira. It needs System 7.0.1 or later.

| Address | What |
|---|---|
| 00000000-3FFFFFFF | RAM; the ROM while the overlay is on |
| 40000000-4FFFFFFF | ROM. The first access ends the overlay |
| 50000000 | VIA1, then each 8 KB: VIA2, then at 50008000 the Ethernet address's PROM, 5000A000 the Ethernet chip, 5000C000 the SCC, 5000E000 the memory controller, 5000F000 SCSI (and its DMA at 5000F100), 50014000 sound, 5001E000 SWIM. All of it again every 256 KB |
| F9000000 | the picture's 2 MB |
| F9800000 | the DAFB's registers: the picture, the "Swatch" timing, the palette |

- **The memory controller** has the starts of the second to fourth banks of memory, in units of 4 MB, six registers of
  one bit for each bank. The ROM puts them 64 MB apart, writes to find their sizes, and then moves them together. On this
  model it looks for two: the 4 MB on the board and the four SIMMs, so double-sided 8 MB SIMMs don't work. MAME
  leaves this out and has the memory in one piece, with which the ROM's own search never ends here.
- **Speed:** Moira counts a 68020's clocks. A 68040 does a DBRA in 3 where a 68020 takes 6, and programs measured by
  speed tests of the time ran about two and a half times as fast on a Quadra 700 as on a IIci at the same 25 MHz, which
  waits for its memory. So the processor's clock is taken as 2.25 times the real one. It is an estimate; the caches are
  not modelled. On the development PC (a Ryzen 7 5800X) it runs at about 1.45 times real time while starting and twice in
  the Finder: the slowest of these models.
- **The SWIM's access** has to take about half a microsecond: the ROM looks 32 times for a byte that comes after 16.
- **White is a little yellow** on the 16- and 21-inch monitors: Apple's "Page-White Gamma" (`devices/video/dafb`).
- **Left out:** the network (its chip is a set of registers with no cable), NuBus and the processor's own slot (empty), a second SCSI
  device, the 16-bit picture that only the Quadra 950 has.

| Tried | Disk | Result |
|---|---|---|
| System 7.1 Disk Tools and Install, 7.5 Disk Tools | 1.44 MB sectors | The Finder; the installer; the start-up bar |
| System 7.5.5 with *Macintosh Demo Games* | hard disk | The Finder, About This Macintosh, the Monitors control panel, 256 and millions of colours |
| Lemmings 1.5.2 | hard disk | Its title |
| Maelstrom, Marathon Demo | hard disk | The Finder rebuilds their desktop files |

## Tests

`src/cores/mac/tests/mac_tests.cpp`, tag `[mac]`: every model started, typed at through its own buttons (the name typed is
then on the disk written back) and replayed from a state; a frame's length and the sound's; two protected originals; a
program from the second drive; starting from a hard disk. The devices have their own: `[iwm]`, `[sony35]`, `[macrtc]`,
`[z8530]`, `[scsi]`, `[adb]` and the disk formats.

## Decisions

- **The SE's SCSI interrupt is level 1**, with the VIA's: MAME's comment on the board's PAL says so, though its code
  raises level 2. The ROM and System 6 poll, so nothing tried here depends on it.
- **Everything follows the ROM's own programs** where a chip's behaviour was in doubt: the drive's lines, the Desktop
  Bus's clock.

## Left out

- The SE's external drive and its expansion slot.
- LocalTalk, printers and modems: the SCC runs, with nothing on its ports.
- The HD 20, the hard disk on the disk drive port.
- A second SCSI hard disk.
- The Desktop Bus transceiver's own program (see `devices/io/adb/README.md`).
- With the sound on and silent, the resting pulse train leaves a 440 Hz tone 62 dB below full scale (seen on the SE): its
  41st harmonic, folded by the synthesiser's steps in time.
- The picture is 512 by 342, with no blank border: a Macintosh's screen has only the black of its tube round it, which
  the bezel draws.

## Sources

- Apple: *Inside Macintosh* volumes I to IV; *Guide to the Macintosh Family Hardware*, second edition.
- Apple: *PowerBook 100 Developer Note* (1991).
- MAME (`macii.cpp`, `macprtb.cpp`, `macquadra700.cpp`, `dafb.cpp`, `ncr53c90.cpp`, `maciici.cpp`, `maclc.cpp`, `v8.cpp`, `rbv.cpp`, `egret.cpp`, `pseudovia.cpp`, `ariel.cpp`,
  `dfac.cpp`, `swim1.cpp`, `asc.cpp`, `nubus*.cpp`, `m68hc05e1.cpp`; `mac128.cpp`, `macrtc.cpp`, `iwm.cpp`, `floppy.cpp`, `ap_dsk35.cpp`, `as_dsk.cpp`, `ncr5380.cpp`,
  `bus/mackbd`, `bus/adb`, and `macadb.cpp` of MAME 0.200): BSD-3-Clause, ported with their notices (`THIRD-PARTY-NOTICES.md`).
- Zilog: *SCC/ESCC User's Manual*. ANSI X3.131-1986 (SCSI-1).
- Mini vMac is GPL-2.0-only, so it was neither read nor used.
