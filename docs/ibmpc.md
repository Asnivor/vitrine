# IBM PC and compatibles

**Status, 22 December 2026.** Core `ibmpc`. Stage 1 of five, the PC (5150) and XT (5160), is being built; section 9 says
what has been seen working and section 11 what is open. The later stages are planned here and not yet offered.

## 1. The machines

| Setting value | Machine | CPU | RAM | Media | ROMs |
|---|---|---|---|---|---|
| `5150` | IBM Personal Computer (1981) | 8088, 4.77 MHz | 64 to 640 KB | two diskette drives; a hard disk from the 1982 BIOS on | BIOS of 24 April 1981, 19 October 1981 or 27 October 1982, with cassette BASIC C1.0 or C1.1 |
| `5160` | IBM PC XT (1983) | 8088, 4.77 MHz | 64 to 640 KB | the same, with 3.5-inch drives from the 1986 BIOS on | BIOS of 8 November 1982 or 9 May 1986, with BASIC C1.1 |

Settings: the BIOS, memory, the display (CGA on an RGB monitor or a composite one, of the first or the later revision;
MDA; Hercules), each diskette drive, the hard disk adapter, the 8087, what is on COM1, and the
joysticks. All are sync settings.

**Order of work.** 1: PC and XT. 2: PCjr, Tandy 1000, Amstrad PC1512 and PC1640, Olivetti M24. 3: AT, a 286 clone, EGA.
4: 386 and 486 clones, VGA and SVGA, CD-ROM. 5: sound cards.

## 2. Sources

| Source | Used for | Licence |
|---|---|---|
| IBM Personal Computer and Personal Computer XT *Technical Reference* | Memory and port maps, the switches, the keyboard's scan codes, the CGA's and MDA's registers and timing, the game port's one-shots | Read as documentation |
| IBM *Options and Adapters Technical Reference* | The Fixed Disk Adapter's commands, status and sense | As above |
| Intel's data sheets: 8088, 8087, 8237A, 8253, 8255A, 8259A, 8272A | The chips ([x86.md](x86.md)) | As above |
| MartyPC (Daniel Balsom), commit 05c0d08 | CGA: the wait states' table, when a mode change takes effect, the card's own sync pulses, snow; that a timer count is always loaded one clock late; the DMA controller's turns on the 8088's bus | MIT |
| reenigne's composite decoder (Andrew Jenner), through MartyPC | The composite monitor's colours | Unlicense |
| MAME `ibmpc.cpp` | ROM names and SHA-1s | BSD-3-Clause |

86Box, PCem and DOSBox were not used.

## 3. Time

The master clock runs at 25.2 GHz (`time.h`), in which the crystals come out whole: 14.31818 MHz is 1760 ticks, the
processor's 4.77 MHz 5280, the timer's 1.193 MHz 21120, the MDA's 16.257 MHz 1550 (to 0.01%). It fits 11 years in 64
bits.

The 8088 is followed clock by clock ([x86.md](x86.md)). At the end of each clock the machine looks whether anything has
an event: the timer every fourth clock, the display every line, the diskette controller every 16 clocks while it works,
and whatever else has said when. A port access brings its device up to the present first.

**Wait states.** A port access has one. The CGA's memory adds what its sequencer takes to give the processor a turn, by
where in the 16-dot cycle the access falls (3 to 8 clocks in practice). The MDA's memory is the same idea with its own
character clock. Memory has none.

**The timer's delays.** Programs that keep in step with the display through the timer interrupt can tell how long a
request takes. The 8253's outputs are passed on 6 dots (419 ns) after its clock, the data sheet's limit being 400 ns; a
request at the 8259 reaches the processor four clocks later (350 ns in the chip, and the processor's synchroniser); and
a count is loaded one timer clock later than the next, since a write always ends too close to it. *Area 5150*'s last
part, which changes the 6845's line length twice a line for 200 lines, runs only with all three, and stays in step over a
range of values round these.

**DMA.** Channel 0 refreshes memory: the timer's channel 1 asks every 15 us or so. The 8237A runs at the processor's
clock. The board gives it the bus once the processor's cycle is in T3 or later, and holds READY low for six clocks from
its S2, so a refresh costs the processor nothing if it isn't at the bus. Channel 2 is the diskettes', channel 3 the hard
disk's.

## 4. Memory map

| Address | Contents |
|---|---|
| 00000-9FFFF | RAM, as far as fitted |
| B0000-B7FFF | MDA: 4 KB, repeated. Hercules: 32 KB |
| B8000-BFFFF | CGA: 16 KB, repeated. Hercules' second page |
| C8000-C9FFF | Hard disk adapter's ROM |
| F6000-FDFFF | BASIC (PC); F0000-FDFFF BIOS and BASIC (XT) |
| FE000-FFFFF | BIOS |

What isn't there reads FFh.

## 5. Ports

Ten address lines are decoded.

| Port | Device |
|---|---|
| 000-01F | 8237A DMA controller |
| 020-03F | 8259A interrupt controller |
| 040-05F | 8253 timer: 0 the clock interrupt, 1 refresh, 2 the speaker |
| 060-07F | 8255A: A the keyboard (on a PC also the first block of switches), B control, C the switches and timer 2 |
| 080-09F | DMA page registers: 81h channel 2, 82h channel 3, 83h channels 0 and 1 |
| 0A0-0BF | NMI mask |
| 200-20F | Game port |
| 320-323 | Hard disk adapter |
| 378-37B | Printer (with a CGA) |
| 3B0-3BF | MDA or Hercules, with its printer port at 3BC |
| 3D0-3DF | CGA |
| 3F0-3F7 | Diskette adapter: 3F2 the drive select, motors, reset and DMA gate; 3F4, 3F5 the uPD765 |
| 3F8-3FF | COM1 |

Interrupts: 0 timer, 1 keyboard, 4 COM1, 5 hard disk, 6 diskettes, 7 printer. The 8087's error is the NMI.

**The diskette controller's unit number goes nowhere**: the output register's two bits select the drive, and only one
whose motor it runs. The 1986 XT BIOS relies on it; its power-on test recalibrates "unit 2".

**Lag.** A frame counts as polled if the program read the keyboard's port, the game port, or the BIOS's key buffer
pointers (0040:001A to 001D), which every BIOS and DOS call for a key looks at. A program that has its own keyboard
interrupt and waits for it shows as lagging while no key moves.

## 6. Pictures

**CGA** (`cga.cpp`): 912 dots by 262 lines, 59.92 Hz, 720 by 240 of them shown: the picture and a border each side,
up to where the 40-column modes' long sync pulse would show as a black strip. The 6845 is stepped a character at a
time; the mode and colour registers act from the dot they are written at. Snow comes from the processor's own
accesses in 80-column text. The composite output is decoded from the signal the card makes, line by line, for the first
card (four grey levels, colours from phase alone) and the later one (with luminance from the RGB bits). The display side
(the beam, how it follows the card's sync pulses, and the decoding) is `color_monitor.cpp`, apart from the card.

**MDA and Hercules** (`mda.cpp`): 882 by 370 at 16.257 MHz, 49.8 Hz. The phosphor is a display setting.

The monitors round them are the IBM 5151 and 5153; a composite CGA gets a Commodore 1702 as a composite monitor of the time.

## 7. Media

- **Diskettes**: plain sector images of 160 KB to 1.44 MB (`.img`, `.ima`, `.dsk`, `.360`, `.vfd`, `.flp`), ImageDisk
  (`.imd`), TeleDisk (`.td0`), HxC (`.hfe`, `.mfm`), SuperCard Pro (`.scp`), `.ipf`, `.fdi`. A plain image is written
  back as itself where the disk still fits it; anything else as an HFE.
- **Hard disk**: a plain image, or a CHD with its own cylinders, heads and sectors. What is written to a CHD is saved
  as a plain image. Images too large for memory are read from their file.

## 8. Firmware

The ROMs are IBM's and Western Digital's and are not shipped. `docs/firmware.md` lists every file with its SHA-1. IBM's
own hard disk ROMs (5000059 and 62X0822) have no local copy, so its adapter isn't offered.

## 9. What has been seen working

All in the release build, on the RGB monitor unless said. "In play" means that the game itself was seen running.

- **Demos**: *8088 MPH* (composite, first card) and *Area 5150*, every part of both, on an XT. *8088 MPH* takes the machine for a
  real PC in its own check of the processor's speed in five starts of six; in the sixth it counts 1665 clocks where it
  expects 1678, because the timer's interrupt lands inside the stretch it measures and moves the refreshes. That depends on
  the moment it is started.
- **Systems**: BASIC C1.0 and C1.1 with every BIOS; PC DOS 3.30 and MS-DOS 3.30A from diskette and from a hard disk.
- **In play**: Battlezone, BurgerTime (RGB and composite), Championship Lode Runner, Commando, Dig Dug, Earthly Delights,
  Frogger, Gremlins, Jumpman, Pac-Man at Thunder Mountain.
- **To the title, a menu or a question**: Archon, Boulder Dash, Bruce Lee, Centipede, Changes, Cutthroats, Defender,
  Destroyer, Dunzhin, F-15 Strike Eagle, Gauntlet, Ghostbusters, Ikari Warriors, Mini-Putt, Ms. Pac-Man, M.U.L.E., One-on-One,
  Paperboy, Super Boulder Dash, Tag Team Wrestling, The Hobbit, Zaxxon.
- **From original tracks with their protection**: Championship Lode Runner (sectors inside others' data), One-on-One and Super
  Boulder Dash (Electronic Arts), BurgerTime (a damaged sector), Dunzhin (Softlock), Mini-Putt (a missing address on track 39),
  Destroyer, Gauntlet, Gremlins, Ikari Warriors, Tag Team Wrestling, Ghostbusters, Cutthroats.

Archon's disk has ten sectors a track and needs the 1982 BIOS or an older one: the 1986 XT BIOS tells the controller that a
track ends at sector 9.

## 11. Open

- *Crossfire* passes its protection and then shows a blank screen. Not explained.
- *Rampage* and *Super Sunday* go to BASIC when started as they are; their disks may not be bootable.
- IBM's own hard disk ROMs are missing, so the adapter is Western Digital's.
- A second serial port, a second printer port and memory beyond 640 KB aren't offered.
