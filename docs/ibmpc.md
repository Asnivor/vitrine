# IBM PC and compatibles

**Status, 26 December 2026.** Core `ibmpc`. Twenty-one machines: the PC, the XT, the PCjr, five Tandy 1000s, the
Amstrad PC1512 and PC1640, the Olivetti M24, the Thomson TO16, five Soviet ones (section 1.1), the AT, and clones with an 80286, an 80386 and an 80486. Section 9 says what has been seen working and
section 11 what is open.

## 1. The machines

| Setting value | Machine | CPU | RAM | Media | ROMs |
|---|---|---|---|---|---|
| `5150` | IBM Personal Computer (1981) | 8088, 4.77 MHz | 64 to 640 KB | two diskette drives; a hard disk from the 1982 BIOS on | BIOS of 24 April 1981, 19 October 1981 or 27 October 1982, with cassette BASIC C1.0 or C1.1 |
| `5160` | IBM PC XT (1983) | 8088, 4.77 MHz | 64 to 640 KB | the same, with 3.5-inch drives from the 1986 BIOS on | BIOS of 8 November 1982 or 9 May 1986, with BASIC C1.1 |
| `pcjr` | IBM PCjr (1984) | 8088, 4.77 MHz | 64 to 640 KB, 128 as sold | one diskette drive, two cartridges, cassette | BIOS with BASIC C1.2 |
| `1000sx` | Tandy 1000 SX (1986) | 8088-2, 7.16 or 4.77 MHz | 256 to 640 KB | two diskette drives | BIOS 01.02.00 |
| `1000hx` | Tandy 1000 HX (1987) | 8088-2, 7.16 or 4.77 MHz | 256 to 640 KB | a 720 KB drive and a second drive | BIOS 02.00.00, with MS-DOS 2.11 |
| `1000tx` | Tandy 1000 TX (1987) | 80286, 8 or 4 MHz | 640 or 768 KB | a 720 KB drive and a second drive | BIOS 01.03.00 |
| `1000tl` | Tandy 1000 TL (1988) | 80286, 8 or 4 MHz | 640 or 768 KB | a 720 KB drive and a second drive | ROM 01.04.02, with MS-DOS and DeskMate |
| `1000sl2` | Tandy 1000 SL/2 (1989) | 8086, 8 or 4 MHz | 512 or 640 KB | a 720 KB drive and a second drive | ROM 01.04.04, with MS-DOS and DeskMate |
| `pc1512` | Amstrad PC1512 (1986) | 8086, 8 MHz | 512 or 640 KB | two diskette drives, a hard disk | Amstrad's of 1986 or 1987 |
| `pc1640` | Amstrad PC1640 (1987) | 8086, 8 MHz | 512 or 640 KB | two diskette drives, a hard disk | Amstrad's of 1987 or 1988 (two) |
| `m24` | Olivetti M24 (1984), in America the AT&T 6300 | 8086, 8 MHz | 128 to 640 KB | two diskette drives, a hard disk | Olivetti's 1.43, or AT&T's 1.1 |
| `to16` | Thomson TO16 (1987) | 8088, 4.77 MHz | 64 to 640 KB | two diskette drives, a hard disk | Thomson's |
| `es1840` | ES-1840 (Minsk, 1986) | K1810VM86 (8086), 4.77 MHz | 512 or 640 KB | two diskette drives | BIOS 4 or 1 |
| `es1841` | ES-1841 (Minsk, 1987) | the same | 512 or 640 KB | two diskette drives, a hard disk | BIOS 2, 1 or 3 |
| `es1845` | ES-1845 (Minsk, 1989) | the same | 512 or 640 KB | the same | one |
| `iskra1030` | Iskra 1030M (1989) | the same | 64 to 640 KB | the same | one |
| `iskra1031` | Iskra 1031 (1989) | the same | 64 to 640 KB | the same | version 2 or 1 |
| `5170` | IBM PC AT (1984) | 80286, 6 MHz, or 8 MHz with the last BIOS | 512 KB to 3 MB | a 1.2 MB drive and a second drive, one or two hard disks | BIOS of 10 January 1984, 10 June 1985 or 15 November 1985, with BASIC C1.10 |
| `at286` | A clone with AMI's D286-6061 BIOS | 80286, 10 or 12 MHz | 1 to 16 MB | as the AT, with IDE disks and CD-ROM | AMI, 9 April 1990 |
| `at386` | A clone with AMI's BIOS of 1992 | 80386SX, 16 MHz, or DX, 25 or 33 MHz | 1 to 16 MB | a 1.44 MB drive and a second drive, one or two IDE disks, CD-ROM | AMI, 6 June 1992 |
| `at486` | A clone with AMI's BIOS of 1991, or Award's | 80486DX, 25 or 33 MHz | 4 to 16 MB | a 1.44 MB drive and a second drive, one or two IDE disks, CD-ROM | AMI, 7 July 1991, or Award 4.50G, which has a PS/2 mouse |

Settings: the BIOS, memory, the display (CGA on an RGB monitor or a composite one, of the first or the later revision;
MDA; Hercules; on the AT and after it also the EGA, the VGA, and the Tseng ET4000 with 1 MB), each diskette drive, the hard disk adapter, the 8087, what is on COM1, the
joysticks, and the year at which a machine's clock starts. All are sync settings.

**Order of work.** 1: PC and XT. 2: PCjr, Tandy 1000, Amstrad PC1512 and PC1640, Olivetti M24. 3: AT, a 286 clone, EGA.
4: 386 and 486 clones, VGA and SVGA, CD-ROM. 5: sound cards.

### 1.1 The Soviet machines

They are PCs with an 8086, so programs see a word of the ROM or of the system's memory in one access, and their own cards.

- **Slots.** Words over the slots take two cycles of eight bits. That, and the waits there, are taken to be the PC's.
- **ES-1840.** Its usual display card (`mda` in `video_es`) is an MDA whose characters are in memory: 8 KB at DC000h, a word for
  each line of a character. The BIOS fills it. The ninth dot is taken to be bit 0 of the odd byte, as the card has nine
  chips. It has no graphics.
- **ES-1841 and ES-1845.** A CGA whose characters are in memory too: bit 0 of port 3DFh puts their 2 KB in the display memory's
  place. The memory boards have a register at 2B0h that exchanges their banks and lets them be read and written.
- **The ES keyboard** has 92 keys, of which nine have codes that no PC has. РУС (`Rus`) and ЛАТ (`Lat`) choose the alphabet and
  Р/Л change it while held. Where the PC has only shifted marks it has keys of their own for `:`, `{`, `}` and `~`. The layout is that of a
  drawing of the ES-1845's.
- **The Iskras' keyboard** is a PC's to the BIOS, with one more key (code 5Ah, `Rus/Lat`) that changes between Russian and Latin. With the Iskra
  1031's second BIOS it does so while held, and code 59h (`Rus/Lat Lock`) for good. It isn't known where they are; ours are beside Space. The letters are the phonetic ones: Q gives Я.
- **The hard disk's program is in the BIOS**: IBM's of 1982 with drives of the maker's own. The ES-1841 only looks for it if a
  switch (bit 3 of the first block) says that there is one. The Iskras select the adapter and look whether it is busy, so
  nothing there must read as zero. `hard_disk_in_bios` fits the adapter.
- **The Iskra 1031's second BIOS** keeps the tables of its keys at C8800h, so its ROMs are seen at C8000h too. That is worked out
  from its program; MAME doesn't map them there.
- Not there: the ES-1841's bus mouse (23Ch); the ES-1842, 1847 and 1849.

## 2. Sources

| Source | Used for | Licence |
|---|---|---|
| IBM Personal Computer and Personal Computer XT *Technical Reference* | Memory and port maps, the switches, the keyboard's scan codes, the CGA's and MDA's registers and timing, the game port's one-shots | Read as documentation |
| IBM *Options and Adapters Technical Reference* | The Fixed Disk Adapter's commands, status and sense | As above |
| Intel's data sheets: 8088, 8087, 8237A, 8253, 8255A, 8259A, 8272A | The chips ([x86.md](x86.md)) | As above |
| MartyPC (Daniel Balsom), commit 05c0d08 | CGA: the wait states' table, when a mode change takes effect, the card's own sync pulses, snow; that a timer count is always loaded one clock late; the DMA controller's turns on the 8088's bus | MIT |
| reenigne's composite decoder (Andrew Jenner), through MartyPC | The composite monitor's colours | Unlicense |
| IBM *PCjr Technical Reference*; Tandy 1000 *Technical Reference Manual*s | The gate arrays, the keyboard's serial signal, ports, the custom chips | Read as documentation |
| MAME `pc_t1t.cpp` (Wilbert Pol) | The PCjr's and Tandy's video registers, page register and pixel formats | BSD-3-Clause |
| MAME `ibmpc.cpp`, `ibmpcjr.cpp`, `tandy1t.cpp` | ROM names and SHA-1s, port addresses | BSD-3-Clause |
| Amstrad *PC1512 Technical Reference Manual* (on seasip.info), and John Elliott's notes there | The bus's and the display memory's waits, the display's registers and fixed timing, the system ports, the keyboard | Read as documentation |
| MAME `pc1512.cpp`, `ams40041.cpp`, `pc1512kb.cpp` (Curt Coder) | How the four planes share the memory with the CGA's modes; the keyboard's matrix; the status register's inverted bits | BSD-3-Clause |
| Tandy 1000 TX, TL and SL *Technical Reference Manual*s | The wait states, the ROM's pages, the ports at FFE8h, the EEPROM, the PSSJ | As above |
| The PC1640's display ROM (40100), read | How its adapter is turned into a CGA or a Hercules card | - |
| MAME `m24.cpp`, `m24_kbd.cpp` (Carl), `cga.cpp` (Wilbert Pol), `mm58174.cpp` | The M24's ports, key matrix, mouse, second mode register and clock | BSD-3-Clause |
| MAME `ec184x.cpp`, `ec1841.cpp` (keyboard), `iskr103x.cpp`, `xsu_cards.cpp` (Sergey Svishchev), `mda.cpp`, `cga.cpp` (Wilbert Pol, Miodrag Milanovic) | The ES machines' memory register, characters in memory and keyboard codes; ROM names | BSD-3-Clause |
| [oldpc.su](http://oldpc.su/pc/ec1840/ec1840.html); the machines' own BIOSes, read | The ES-1840's switches and clock; the hard disk's tables and tests, the keyboards' codes | Read as documentation |
| [ES1845_keyboard.jpg](https://commons.wikimedia.org/wiki/File:ES1845_keyboard.jpg) | Where the ES keyboard's keys are | Public domain |
| Gravis *UltraSound Software Development Kit*; IBM *PS/2 Mouse Technical Reference* | The two devices | Read as documentation |
| IBM *Personal Computer AT Technical Reference* | The AT's ports, configuration memory, disk adapter and keyboard | Read as documentation |
| IBM *Enhanced Graphics Adapter* and *PS/2 Hardware Interface Technical Reference* | The EGA's and VGA's registers | As above |
| Tseng Labs *ET4000 Graphics Controller* data book | Its banks, extended registers and key | As above |
| The AT's and the clones' own BIOSes, read | What they keep in the configuration memory, and which chip set registers they look at | - |
| TOPBENCH's database of real machines (Jim Leonard) | The waits that no manual gives (sections 3 and 10) | Its figures, compared |
| The Tandys' own BIOSes, read | What A0h's memory bits and the EEPROM's words do | - |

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

**The PCjr and the Tandys** share their memory with the display, which takes most of its time:
the processor gets one access in every 16 dots on the PCjr and one in 8 on the Tandy, and waits for it. For the PCjr that is an
assumption from the memory's width. The Tandy's follows the HX's manual, whose video chip holds its wait line low for 35 to 600 ns,
from up to 150 ns after the command. A PCjr's display refreshes the memory; a Tandy 1000 SX does it by DMA like a PC. Its DMA
controller stays at 4.77 MHz when the processor runs at 7.16, so there the six clocks are nine of the processor's. At 7.16 MHz
the board's own memory adds a wait state: the EX's and HX's manuals say "typically one or two", and one is fitted to a real
SX's figures (section 10). A second wait state for ports at that speed is an assumption. The sound chip holds READY for 32
of its own clocks at each write.

**The PC1512** has a bus of 16 bits for its memory and ROM, and one of 8 for everything else, with waits its manual gives:
4 for a byte of memory and 12 for a word, 6 and 16 for ports. Its display's memory makes the processor wait 12 to 46
clocks. The manual gives those two figures, and that the most happens at most once a line, but not how they come about. We
give it a turn every 64 dots, which is fitted to a real one's figures (section 10): the most then happens oftener than the
manual says. The DMA controller runs at half the processor's 8 MHz, so a refresh holds READY for twelve of its clocks.

**The Tandy TX and TL** (`tandy286_board.cpp`) have the AT's processor on a Tandy's board. Their manuals give the waits at 8 MHz:
one for the board's own memory, four for a byte in a slot or at a port. Real ones are slower than that, evenly over all code:
13 clocks in every 15 us on the TX and 20 on the TL are fitted to their figures (section 10), and unexplained. Nothing lies beyond the first megabyte, where addresses wrap round.

**The M24's** timer runs at 1.2288 MHz and not the PC's 1.1932, so its BIOS clock gains 3% on a PC's and `SOUND` is as much
sharper. That is MAME's figure. Its waits in the slots are taken to be the PC1512's, an assumption. A refresh's 18 clocks, and 8 for the display's memory, are
fitted to an AT&T 6300's figures (section 10).

**The AT and the clones** (`at_board.cpp`, `at_machine.cpp`) use the later processors' cores, which count an instruction's
clocks as Intel's tables give them and don't step through a bus cycle ([x86.md](x86.md)). Devices are brought up to the
moment of each access. Memory has one wait state on the AT, as IBM's has. Its two DMA controllers take the bus for a transfer
at half the processor's clock. The clones' wait states are assumptions, and no cache is modelled: a 486's own cache is taken
as always hit.

**The EGA's memory** gives the processor one cycle in five in the modes of full width and three in the others, as IBM's manual
says of the sequencer's Clocking Mode register. The time from one turn to the next is then that of 16 dots. An access is taken
to be noticed at one turn and served by the next, which is fitted: it comes within a tenth of real ATs' figures at 6 and at 8 MHz.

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

**PCjr.** The display's memory is the first 128 KB of RAM, seen also at B8000 through a window of 16 KB that the page
register (3DFh) moves. Cartridges sit at D0000, E0000 and E8000, the BIOS and BASIC at F0000. With 64 KB, the memory
answers twice and the display works at half the bandwidth.

**Tandy.** The display's memory is the last 128 KB. A0h says where in the address space that is; the BIOS puts it out of
the way, counts what is left, and then puts it on top. The HX's system board has 256 KB, the lower half of which stays
under the display's. A0h's lowest bit takes the window at B8000 off the bus for a video card. The BIOS ROMs are at F8000
(SX) and E0000 (HX).

**The TL and SL/2** have 512 KB of ROM in pages of 64 KB at E0000, chosen at FFEAh, and the BIOS always at F0000. FFE8h has A0h's
place. The 640-dot mode of sixteen colours takes 64 KB, seen at A0000.

**PC1512.** The display's 64 KB are behind the 16 KB at B8000, and the BIOS is at FC000. The PC1640 has an EGA's
memory, its adapter's ROM at C0000, and the BIOS at the same place. The M24's display has 32 KB at B8000.

**AT and clones.** 640 KB at 0, the video memory at A0000, its card's ROM at C0000, the BIOS at F0000 and again at the top
of the address space, and the rest of the memory from 100000 on. Line A20 goes through the keyboard controller, and on the 386
and 486 also through port 92h. The 386's BIOS opens it for its own block moves in its chip set (register 87h at ports 22h
and 23h).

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
| 3F0-3F7 | Diskette adapter: 3F2 the drive select, motors, reset and DMA gate; 3F4, 3F5 the uPD765; in the 1000 TL and SL/2, 3F7 the drives' changed line |
| 3F8-3FF | COM1 |

The PCjr differs: 060-067 the 8255A with the keyboard's line and latch, 0A0 the NMI mask (reading it clears the latch),
0C0 the sound chip, 0F2, 0F4 and 0F5 the diskettes with a three-second watchdog and no DMA, 2F8 its own serial port on
interrupt 3, 3DA the gate array, 3DF the page register; the display's vertical sync is interrupt 5. The Tandys have one chip
in place of the 8255A (62h's bit 3 is the processor's speed, bit 4 the HX's EEPROM), A0h as above, the sound chip at 0C0,
the gate array at 3DAh and 3DEh, the page register at 3DFh, and the HX's EEPROM at 37Ch.

The PC1512 has registers in place of the 8255A and the switches: its BIOS writes what it finds to 064 and 065, and
programs read it back at 060 and 062 as on a PC. Any write to 066 resets the machine and keeps its memory. 070 and 071 are
the clock (an MC146818, interrupt 2), 078 and 07A the mouse's counters, and 3DD to 3DF the display's planes and border.

The M24 has at 060 to 064 a controller that takes commands and has its own program, at 066 and 067 its switches, and at 070 to 07F a
clock that knows no year (MM58174). Both microcontrollers of its keyboard, a TMS7000 and an 8049, run their own ROMs, and
the mouse is plugged into the keyboard.

AT&T's BIOS 1.1 (the same bytes as Olivetti's 1.1) starts DOS 2.1 and 3.1, and not 3.2 or 3.3. Its INT 15h handler ends, at
F85Ch, in a near return where a far one belongs, and DOS calls that interrupt as it starts from 3.2 on. Olivetti put the byte
right in 1.21.

Award's BIOS was made for VIA's VT82C486A. It reads that chip set's register 32h, through A8h and A9h, to learn whether a hard
disk's shape can be kept in shadow memory. The clone answers that there is none, and the BIOS keeps the shape in RAM.

The AT and the clones have a second 8259A at 0A0 and a second 8237A at 0C0 (its channels carry words), the keyboard
controller (an 8042) at 060 and 064, the clock and configuration memory (MC146818) at 070 and 071 with the NMI mask in
070's top bit, page registers for seven channels, the coprocessor's busy latch at 0F0, the hard disk at 1F0 to 1F7 and 3F6, and at
3F7 the diskettes' data rate (written) and changed line (read). The clones' controllers answer only at their own two
addresses, since AMI's BIOS looks for a chip set at 022.

**Configuration memory.** It is filled in from what is fitted, at each start from cold and whenever a hard disk is put in, so
that the machine's set-up program is never needed. The clones' BIOSes take a drive of type 47, whose shape is the disk's own. IBM's
AT only knows the shapes in its ROM's table: a disk of another shape isn't found there. AMI's own options are left as its
set-up program would put them, and what is changed in it is kept.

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

**PCjr and Tandy** (`jr_video.cpp`): the CGA's timing, with the 16-colour modes of 160 and 320 dots, four colours at
640, and a palette whose registers act at once, wherever the beam is. The Tandy keeps the CGA's own registers beside the new
ones. Its 80-column text has nine lines to a row, 225 in all.

**PC1512** (`amstrad_video.cpp`): the CGA's modes, a third palette in place of the composite one, and 640 dots of 16
colours from four planes. Of the 6845 only the character's height, the start address, the cursor and the light pen are
there: programs that change the lines' or the field's length for an effect get none.

**The TL and SL/2** add 640 by 200 dots of sixteen colours to the Tandys' modes.

**PC1640** (`iga.cpp`): an EGA of 256 KB on Amstrad's enhanced colour monitor or its plain one. A switch makes a CGA of it, and with the
monochrome monitor a Hercules card, with the 6845's own registers.

**M24** (`m24_video.cpp`): a CGA to programs, with twice the lines: text of 16 lines to a character, and a mode of 640 by 400 dots in two
colours. A PROM turns the 6845 values that a program has for a CGA into its monitor's 432 lines at 59.9 Hz.

**EGA, VGA and ET4000** (`devices/video/ega_vga`): drawn a character clock at a time, so that a register changed in the
middle of a line acts from there on. The EGA has 256 KB and IBM's 5154, whose 350-line modes have 64 colours and whose 200-line
modes sixteen. The VGA's 200-line modes are drawn twice over, in 400 lines at 70 Hz, and 480 lines come at 60 Hz. The ET4000 has 1 MB,
with 256 colours up to 1024 by 768 in banks of 64 KB.

**MDA and Hercules** (`mda.cpp`): 882 by 370 at 16.257 MHz, 49.8 Hz. The phosphor is a display setting.

The monitors round them are the IBM 5151, 5153 and, for the EGA, 5154, and a 14-inch one of no maker for the VGAs; a composite CGA gets a Commodore 1702 as a
composite monitor of the time. The PC1512 has the 5153 too, as the nearest to its own PC-CM. The PC1640 has the 5154, 5153 or 5151 by its
setting, and the M24 the 5153, since their own monitors aren't modelled.

## 7. Media

- **Diskettes**: plain sector images of 160 KB to 1.44 MB (`.img`, `.ima`, `.dsk`, `.360`, `.vfd`, `.flp`), ImageDisk
  (`.imd`), TeleDisk (`.td0`), HxC (`.hfe`, `.mfm`), SuperCard Pro (`.scp`), `.ipf`, `.fdi`. A plain image is written
  back as itself where the disk still fits it; anything else as an HFE.
- **PCjr cartridges** (`.jrc`, or the ROMs alone as `.bin` and `.rom`), two at once. Putting one in or taking it out
  restarts the machine, as it does the real one. A `.jrc` says its address; a bare ROM goes to E0000 if it begins as a
  program does, else to where a second half belongs. A cartridge of two 8 KB ROMs in two files takes both slots.
- **The HX's settings** are kept in its EEPROM (`Tandy1000HX-eeprom` among the save files). A new one starts the DOS in the ROM,
  whose menu lists the programs on the diskette, F4 starting from the diskette itself.
- **The TL's and SL/2's settings** are kept in the same way. A setting says whether they start from the diskette or from DeskMate in the ROM.
- **The PC1512's and PC1640's settings** are kept by its clock's batteries (`AmstradPC-clock`). With none kept, the BIOS puts in its
  own and asks for the date.
- **Hard disk**: a plain image, or a CHD with its own cylinders, heads and sectors. What is written to a CHD is saved
  as a plain image. Images too large for memory are read from their file.

- **The AT's and the clones' configuration** is kept by their batteries, a save file for each model.

- **CD-ROM** (the clones): an ISO, a CHD, or a cue sheet with its tracks, in an ATAPI drive alone on the second IDE cable
  (170h to 177h and 376h, interrupt 15). DOS needs the drive's driver and MSCDEX, as it did. A disc's own sound goes through
  the Sound Blaster's mixer.

### Sound

The speaker is on the timer's third counter in every machine. The Tandy TL and SL/2 have a converter of 8 bits with DMA beside
their sound chip (`devices/sound/pssj`). The machines with slots (all but the PCjr and the HX) take one
sound card, a converter or a printer at the printer port, and a MIDI interface (`sound_cards.cpp`):

| Card | What | At |
|---|---|---|
| AdLib | YM3812 | 388h |
| Creative Game Blaster | two SAA1099s | 220h |
| Sound Blaster 1.5, 2.0 | YM3812 and the DSP; the 1.5 has the two SAA1099s too | 220h, interrupt 7, DMA 1 |
| Sound Blaster Pro 2 | YMF262, stereo samples, the mixer | the same |
| Sound Blaster 16 | YMF262, 16-bit samples | 220h, interrupt 5, DMA 1 and 5 |
| Covox Speech Thing, Disney Sound Source | a converter of 8 bits; Disney's has a queue of 16 bytes at 7 kHz | the printer port |
| Gravis UltraSound, 1 MB (286, 386 and 486 clones, beside another card) | the GF1's 32 voices (`devices/sound/gf1`) | 240h; a program chooses its interrupt and DMA channel |
| Roland MPU-401 (`devices/io/mpu401`) | both its modes, with an MT-32 or CM-32L on it ([midi-module.md](midi-module.md)); kept as a MIDI file | 330h, interrupt 2 (9) |

On an XT the 16's interrupt is the hard disk's, so it is for the clones only. The mixer starts where Creative's set-up program would
leave it, with everything at the top. The FM chips are ymfm's.

## 8. Firmware

The ROMs are their makers' and are not shipped. `docs/firmware.md` lists every file with its SHA-1.

- **The hard disk adapter** of the XT and its like has a Western Digital ROM or either of IBM's: 5000059 of 1982 (6359121 is the
  same), which knows drives of 5 to 21 MB but not the usual 20 MB one of 615 cylinders, and 62X0822 of 1985, which does.
- **The AT's BIOS of 15 November 1985** is that of the 8 MHz model, so choosing it sets the speed. Its two dumps differ in their part numbers
  only; 61X9266 and 61X9265 are the ones looked for.
- **Supersoft/Landmark diagnostics 1.2** can stand in the BIOS's place on the 5150, the 5160 and the 5170, as they did in a workshop.
- **The Award BIOS** takes hard disks of types 48 and 49 with their shapes at 1Eh and 26h of the configuration memory, and clears a type 47.

## 9. What has been seen working

All in the release build, on the RGB monitor or the VGA's unless said. "In play" means that the game itself was seen running.

- **Demos**: *8088 MPH* (composite, first card) and *Area 5150*, every part of both, on an XT.
- **PC and XT**: BASIC C1.0 and C1.1 with every BIOS; PC DOS 3.30 and MS-DOS 3.30A from diskette and from a hard disk. In play:
  Battlezone, BurgerTime (RGB and composite), Championship Lode Runner, Commando, Dig Dug, Earthly Delights, Frogger, Gremlins,
  Jumpman, Pac-Man at Thunder Mountain. To the title, a menu or a question: Archon, Boulder Dash, Bruce Lee, Centipede, Changes,
  Cutthroats, Defender, Destroyer, Dunzhin, F-15 Strike Eagle, Gauntlet, Ghostbusters, Ikari Warriors, Mini-Putt, Ms. Pac-Man,
  M.U.L.E., Operation Wolf, Paperboy, Super Boulder Dash, Tag Team Wrestling, The Hobbit, Zaxxon.
- **PCjr**: BASIC C1.20 and cartridge BASIC J1.00; PC DOS 2.10; *Exploring the IBM PCjr* and the *Sampler*. In play:
  King's Quest, Crossfire, Demon Attack, Mouser, Pitfall II, ScubaVenture, Fraction Fever. To the title or menu: River Raid, Mine Shaft,
  Microsurgeon, Touchdown Football.
- **Tandy**: MS-DOS 3.30 (SX), MS-DOS 3.20 and the DOS in the ROM (HX); King's Quest in play; Operation Wolf to its title in 16
  colours; Transylvania to its first question. SX: Championship Lode Runner and Super Boulder Dash in play, One-on-One's demonstration match,
  BurgerTime and Dunzhin to their titles, Mini-Putt to its choice of display. TX: MS-DOS 3.20, Personal DeskMate 2's desktop in 640 dots, King's Quest in play.
- **PC1640**: MS-DOS from its own system disk, with the mouse driver; Chip 'n Dale: Rescue Rangers' story in the EGA's 16 colours;
  Revenge of Doh to its choice of controls; Zaxxon to its choice of players.
- **M24**: PC DOS 2.10 and 3.10; Alley Cat to its instructions.
- **PC1512**: the self-test, which looks at the display's timing, the clock, the mouse's counters and the serial and printer ports;
  MS-DOS 3.20 with Amstrad's mouse driver; DOS Plus 1.2 and GEM's desktop in 16 colours. In play: Psi-5 Trading Company, Commando,
  Championship Lode Runner. To the title or a question: Alley Cat, Tag Team Wrestling, Dig Dug, Super Boulder Dash, BurgerTime, Mini-Putt.
- **AT**: BASIC C1.10 with both BIOSes and every display; PC DOS 2.10.
- **286 clone**: MS-DOS 6.22 from an IDE disk. In play: Prehistorik (CGA pictures). To its menu: Renegade.
- **386 and 486 clones**: MS-DOS 6.22; Windows 3.1, whose About box says "386 Enhanced Mode", with Solitaire in play; Doom and Heretic
  (DOS/4GW), Wolfenstein 3D, Lemmings (the VGA's split screen), The Blues Brothers, Les Aventures de Moktar, Gods, Rick Dangerous,
  Blockout, Xenon 2, Xargon, Commander Keen 1, 6 and Dreams, Epic Pinball, Cosmo's Cosmic Adventure, Prince of Persia, Zeliard, Operation Wolf,
  Skweek and Space Harrier in play, and Indianapolis 500's demo. To a level's or a match's first screen: Rick Dangerous 2, Speedball. To a menu, a
  question from the manual or an installer: Lotus 3, Golden Axe, Monkey Island, Loom, Stunts, Double Dragon, Castlevania, Silpheed, King's
  Quest V, Wing Commander, Syndicate, Dune II, Indiana Jones and the Fate of Atlantis, Mega Man, Space Quest III, Out Run, Pit-Fighter.
- **From original tracks with their protection**: Championship Lode Runner (sectors inside others' data), One-on-One and Super
  Boulder Dash (Electronic Arts: a track of 96 overlapping sectors, some deleted and some with damaged IDs), BurgerTime (a damaged sector), Dunzhin (Softlock), Mini-Putt (a missing address on track 39),
  Lemmings (an area without flux), Rick Dangerous 2, Destroyer, Gauntlet, Gremlins, Ikari Warriors, Tag Team
  Wrestling, Ghostbusters, Cutthroats, The Blues Brothers, Moktar, Prehistorik.
- **Sound**: the AdLib, Sound Blaster 2.0 and Pro, Disney Sound Source and MPU-401 (904 messages of its introduction) in Prince of Persia; the
  Sound Blaster 16 in Epic Pinball, in stereo, and the UltraSound in the same (240h, interrupt 11, DMA 7), its music measured in a recording; the Game Blaster in Operation Wolf, which finds it, on the Tandy and the XT; a CD's own track, a tone made for the
  purpose, at its pitch and levels. The Covox has played only a sawtooth from a small program.
- **ET4000**: 640 by 480, 800 by 600 and 1024 by 768 in 256 colours, set by its BIOS and filled through its banks.

- **The Soviet machines**: Alfa-DOS 1.05 on the ES-1840, with letters typed in Russian and Latin; on the ES-1841 Alfa-DOS 2.01, M86 3.2 (a CP/M-86),
  the maker's demonstration, the `voice41` disk as far as M86's prompt, and TPS as far as its list of printers; a hard disk partitioned by `ФДИСК`, formatted by
  `ФОРМАТ C:/С` (answer `+`) and started with no diskette. Alfa-DOS on the ES-1845. MS-DOS 2.11 and PC DOS 3.3 on both Iskras, the first from a hard disk too; on the TO16
  from a diskette. The BASIC and text-editor disks don't start by themselves. A disk image of 10,653,696 zeros (306 by 4 by 17) is one they all know.
- **IBM's hard disk ROM of 1982** finds a disk; it had been refused, as our adapter asked for a command's data at once.

What a title needs that isn't obvious:

- *Alley Cat* takes the first key as the end of its title and asks about the joystick only then: press N, wait, and press N again.
- Archon's disk has ten sectors a track and needs the 1982 BIOS or an older one: the 1986 XT BIOS tells the controller that a
  track ends at sector 9.
- A disk without DOS on it doesn't start by itself. The `.mfm`s of *Defender of the Crown* and *Mini-Putt* have none ("Non-System disk"; a PC1512 and
  a 1000 SX show only a cursor); *Gauntlet*'s and *Rampage*'s
  only keep the place of IBMBIO.COM and IBMDOS.COM, with zeros or rubbish in them. Start DOS, change disks at its prompt, and type `DOC`, `MP`, `GAUNTLET` or `RAMPAGE`.
  The Tandy HX has a DOS of its own, which Escape in its menu leads to.
- *Rampage* is a 3.5-inch disk of 720 KB: drive A must be one. On an XT it seems to stop once the display is chosen (nothing for three
  minutes). It slows the timer's channel 1 forty times, by which IBM's BIOS of 1986 counts its waits for the drive's motor. It runs on the Tandy HX.
- *Crossfire*'s disk is the PCjr's edition. It asks the BIOS for mode 9 without looking which machine it is on. A PC's BIOS has no mode 9 and
  reads past the end of its table, to a value that turns the picture off. The game plays on the PCjr and shows its title on the Tandy.
- *Dunzhin* stays at "Now Loading" on the PC1512, and should on every machine with an 8086. Its loader writes a far jump over the instructions it is about to
  run, and the last byte it writes is four bytes ahead: beyond the 8088's queue of four bytes, inside the 8086's of six, which has the
  old byte by then. It runs on the 5150, the 5160 and the 1000 SX.
- *One-on-One*'s tracks are Tandy's own edition. It looks for a 21h at F000:C000, as the Tandy 1000's BIOS has, and waits for ever on anything else.
- *Super Sunday*'s original tracks take about 100 seconds to reach the first question on a PC.
- Rick Dangerous 2 looks where DOS reads its key file from, so MS-DOS's SMARTDRV must not cache drive A (`smartdrv a-`).
- The ATAPI driver used here (ATAPICD.SYS, 1998) has 386 instructions and hangs on the 286 clone. Its CD-ROM needs an older driver.
- Xargon hangs if it is started while the low byte of the BIOS's tick count is about 7Bh to 7Fh. That is in the program.

**Our own test ROM** (`tests/roms/ibmpc`) runs on the PC, the XT, the Soviet machines, the TO16, the PC1512 and the ATs, on a monochrome adapter, a colour adapter
or a VGA. It tests the memory, the timers, the length of a picture, the DMA, floppy, keyboard, serial, printer and clock chips and every key of three
keyboards. The PCjr, the Tandys, the PC1640 and the M24, an EGA and the sound cards have no part in it yet.

## 10. Timing tests and speed

| Test | Here | A real machine |
|---|---|---|
| *8088 MPH*'s own check of the processor, on an XT | 1678 clocks in five starts of six, 1665 in the sixth | 1678 |
| *Area 5150*'s last part, which has to stay within a few clocks of the beam for a whole picture | in step to its end | in step |
| BASIC's `SOUND`, from the timer's third counter | at its pitch | - |

In the sixth start the timer's interrupt lands inside the stretch that *8088 MPH* measures and moves the refreshes. That depends on
the moment it is started.

**TOPBENCH** (its stub, 0.97e) measures five pieces of code in microseconds. Its database has the same figures from real machines. In
order: block moves in memory, a mixture of instructions, the display's memory, addressing modes, and a 3D game's mixture.

| Model | Database entry | Real | Ours | Ours before the fitting |
|---|---|---|---|---|
| 5150, CGA | UID3B8536B | 3774, 1753, 2648, 1935, 1851 | 3773, 1749, 2712, 1923, 1837 | 3773, 1749, 2712, 1923, 1837 |
| Tandy 1000 SX, 7.16 MHz | UID9890FEE | 2732, 1392, 1731, 1584, 1435 | 2766, 1386, 1667, 1574, 1423 | 2458, 1140, 1335, 1251, 1215 |
| PC1512 | UIDF341B18 | 2024, 787, 2961, 1034, 879 | 1983, 778, 3102, 1030, 859 | 1901, 755, 2302, 992, 843 |
| PC1640 | none; a PC20 has | 2015, 792, 1976, 1020, 878 | 1982, 779, 1246, 1030, 862 | 1901, 753, 1237, 994, 841 |
| M24 (AT&T 6300) | UID86A252875 | 2143, 838, 1049, 1115, 925 | 2115, 837, 1169, 1112, 911 | 1977, 776, 1306, 1018, 868 |
| Tandy 1000 TX | UIDAFD683E | 1004, 429, 926, 568, 424 | 1023, 408, 845, 513, 408 | 907, 362, 616, 458, 370 |
| Tandy 1000 TL | UIDB444D0F28 | 1034, 463, 1029, 598, 456 | 1086, 445, 882, 548, 445 | - |
| 5170, 6 MHz, EGA | UID6DBA12B5A1 | 1245, 542, 1477, 705, 526 | 1272, 512, 1630, 645, 515 | 1271, 512, 756, 645, 514 |
| 5170, 8 MHz, EGA | UID35CB359 | 923, 397, 1470, 514, 388 | 940, 378, 1370, 476, 380 | 938, 378, 559, 476, 380 |
| 286 clone, 12 MHz, VGA | several | 614 to 641, 264 to 337, 374 to 852, 343 to 424, 260 to 291 | not changed, nor measured again | 625, 252, 538, 316, 252 |
| 386 clone, 33 MHz, VGA | several | 193 to 204, 76 to 130, 178 to 324, 73 to 154, 91 to 128 | not changed, nor measured again | 200, 67, 506, 62, 69 |
| 486 clone, 33 MHz, VGA | a local-bus ET4000 | 143, 44, 143, 31, 43 | not changed, nor measured again | 144, 39, 496, 31, 41 |

Section 3 says which waits come from manuals and which are fitted to these figures. Left as they are:
- the 5150's display memory, 2.4% slow: no reason was found for a shorter wait, and *8088 MPH* and *Area 5150* depend on it;
- the 5170's instructions, up to 9% fast: the processor's clocks are those of a recorded chip without wait states
  ([x86.md](x86.md)), so perhaps its prefetching loses more to a wait state than ours does. Nothing here shows it;
- the TX's and TL's processor speed: TOPBENCH calls ours 7.16 MHz and the real ones 8, so a real one doesn't lose its time quite so evenly;
- the clones, as the boards of the time differ more than that.

**Landmark's** (Supersoft's) ROM diagnostics 1.2, in the BIOS's place, with 640 KB, a CGA and a diskette: the 5150 and 5160 finish a pass without an error.
The 5170 passes every test and counts two errors a pass. The ROM begins with its beeps for a dead display after every reset of the processor, and a
reset is how it leaves protected mode; `minuszerodegrees.net` describes the first of the two on good machines. Its test of protected mode takes 22
seconds here and 25 there.

**CheckIt 3.0** names every part of the 486 clone correctly. It gives 16574 Dhrystones at 33 MHz, the 386 clone 9749 and the 5170 at 6 MHz 1163.

**Speed**, in frames a second of `vitrine-cli run` in the release build, from power-on (the slowest stretch seen on the 486: Wolfenstein 3D
in play ran at 267). Measured on 23 December 2026, one run each on a Ryzen 7 5800X with no build or test suite running. A model needs
one and a half times its own picture rate.

| Model | Frames a second | Needed |
|---|---|---|
| 5150 | 171 | 90 |
| 5160 | 178 | 90 |
| PCjr | 207 | 90 |
| Tandy 1000 SX | 148 | 90 |
| Tandy 1000 HX | 131 | 90 |
| PC1512 | 142 | 90 |
| 5170 | 393 | 90 |
| 286 clone | 290 | 105 |
| 386 clone | 180 | 105 |
| 486 clone | 135 | 105 |

## 11. Open

- The ES-1841's bus mouse, and whether the ES-1840's processor ran at 4.77 MHz (MAME has 4.1).
- The TO16's faster speed (9.54 MHz), and its card's Hercules and Plantronics modes beside the CGA's (Wikipedia); the display setting has a
  Hercules card instead.
- *Arkanoid* and *Bubble Bobble* (Taito) say that their key disk isn't there. They read 8192 bytes across the index and look at how the
  track's end joins its beginning; in the `.mfm` images every track has been cut to the same 99904 cells, so the join is lost.
- An area without flux reads as mostly ones (fifteen bits of sixteen), in both kinds of drive. *Lemmings* shows that most must be; the share is ours.
- The 386's BIOS calls every 386 an "80386SX".
- An XT takes no EGA or VGA.
- The Tandy 1000 SL isn't offered, as its ROMs aren't dumped (the SL/2's are). The Tandys take no hard disk. The TL's clock chip (DS1215), its
  monochrome mode of 350 lines and its display's second 128 KB are not there, nor the PSSJ's recording.
- The M24 has no Z8000 board. Which of its keyboard's codes Shift gives in the 8049's matrix (2Ah, 36h) is an assumption.
- AMI's BIOSes of the 386 and 486 clones know a PS/2 mouse, but their maker's option (bit 4 of F000:0280) has it off, as boards without the
  socket had. So the mouse comes with Award's BIOS only, whose option is bit 7 of F000:FFEC: on in `3073.bin` of 2 November 1994, which
  is used, and off in `306gcd00.awd` of the 20th, for the same board.
- The MPU-401 has only its UART mode, not its own sequencer.
- The hard disk adapter is modelled by its commands. The Z80 programs of IBM's two (104648D and 104839E) are kept with the local ROMs but not run.
- The PCjr's and Tandy's waits for shared memory are worked out, not measured (section 3).
- The PC1512's image of *Bruce Lee* runs into nothing, on the 5150 too; the 5150's own image runs.
- A second serial port, a second printer port and memory beyond 640 KB aren't offered.
