<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# ZX Spectrum

**Status: built** (Vitrine's first core). This page is the map; each topic has its own document. The source and
what was ported from where are in [`src/cores/zxspectrum/README.md`](../src/cores/zxspectrum/README.md).

## The core

A port of ZXHawk, BizHawk's Spectrum core, onto Vitrine's shared devices: the Z80 (Vitrine's rewrite of BizHawk's
`Z80AOpt`), the AY, the beeper, the tape and the disk controllers. ZXHawk's control names, SyncSettings values and
class structure are kept, so movies' input logs and fixes carry across. Where ZXHawk and the hardware (or Fuse)
disagree, Vitrine follows the hardware; movies need not sync with BizHawk's.

**Models** (`machine`): the 16K, 48K, 128K, +2, +2A and +3, the Pentagon 128 and the Scorpion ZS-256 (decision 13),
Timex's TC2048, TC2068 and TS2068 ([below](#the-timex-machines)), the TK90X, TK95, Inves Spectrum+ and Didaktik
Gama ([below](#the-48k-clones)), the [Didaktik M and Kompakt](#the-didaktik-m-and-kompakt), the [Hobbit](#the-hobbit), the
[ATM Turbo, Turbo 2 and 2+](#the-atm-turbos) and the [Elwro 800 Junior](#the-elwro-800-junior), and ICE Felix's
[HC-85, HC-90, HC-91, HC-2000 and HC-91+](#the-hcs), the [Byte](#the-byte), the [Leningrad](#the-leningrad), the
[KAY-1024](#the-kay-1024), the [Profi](#the-profi) and the [CoBra](#the-cobra).
The Amstrad ROMs ship in `firmware/zxspectrum/`; the Pentagon, Scorpion, Timex, clones' and TR-DOS ROMs come
from the user.

## Topics

| Topic | Where |
|---|---|
| The ULA's timing, contention, the floating bus, Issue 2/3 EAR behaviour, from Ferranti's own drawings | [ferranti-ula.md](ferranti-ula.md) |
| ULAplus (the 64-colour palette) | [ulaplus.md](ulaplus.md) |
| Tape loading: accelerated loaders (on by default) and flash loading (off) | decision 11 in [README.md](README.md) |
| The tape and disk panels; turning a tape or a snapshot into a +3 disk | [tape-disk-panels-and-tape-to-disk.md](tape-disk-panels-and-tape-to-disk.md) |
| The +3's uPD765 against Kevin Thacker's suites | [fdc-suites.md](fdc-suites.md) |
| Disk interfaces: MGT +D and DISCiPLE, Opus Discovery, Didaktik 40/80, Beta 128 | [plusd.md](plusd.md), [opus.md](opus.md), [didaktik80.md](didaktik80.md), [beta128.md](beta128.md) |
| Interface 1 and Microdrives | [interface1.md](interface1.md) |
| Multiface One, 128 and 3 | [multiface.md](multiface.md) |
| ZX Printer | [zx-printer.md](zx-printer.md) |
| Currah MicroSpeech | [currah-microspeech.md](currah-microspeech.md) |
| ZXC2/ZXC3/ZXC4 banked Interface 2 cartridges | [zxc-cartridges.md](zxc-cartridges.md) |
| RZX input recordings | [rzx.md](rzx.md) |
| AY music in the jukebox, and ripping a game's music to `.ay` | [jukebox.md](jukebox.md) |
| Snapshots: `.sna`, `.z80` and `.szx` in and out | the core's README |

## The 48K clones

`machine/clones.*`, `machine/ula.*`. The timings and the Inves's bugs follow ZEsarUX, whose author measured them on real
machines; the ports of the Gama's 8255 are Didaktik's.

| `machine` | Machine | Frame | Contention, floating bus | Its own |
|---|---|---|---|---|
| `MicrodigitalTK90X` | Microdigital TK90X (Brazil, 1985) | 228 T by 262 lines at 60 Hz (59,736 T), or by 312 at 50 Hz (71,136 T): `tk_television` | as the 48K, from 95 T into line 38 or 64 | UDG and TRACE; messages in Portuguese or Spanish, chosen as it starts |
| `MicrodigitalTK95` | Microdigital TK95 (Brazil, 1986) | as the TK90X | as the TK90X | a full-travel keyboard and a revised ROM |
| `InvesSpectrumPlus` | Investronica Inves Spectrum+ (Spain, 1986) | 228 T by 312 lines (71,136 T) | none; the bus reads &FF | below |
| `DidaktikGama` | Didaktik Gama (Czechoslovakia, 1987) | as the 48K: it has Sinclair's own ULA | as the 48K | a second 32K and an 8255 |

- **Clocks.** The TKs' is the published 3.58 MHz, taken as 3.579545 MHz. No source gives the Inves's: 3.5469 MHz is
  inferred from its frame length and a 49.86 Hz picture.
- **The joystick.** The TK90X's and TK95's socket is a Sinclair one (6 to 0). The Inves and the Gama take a Kempston; the
  Gama's plugs into its 8255.
- **The Inves's gate array**:
  - Its interrupt comes where the picture begins, not in the blanking above it. A frame here starts at the interrupt, so
    the border over the picture is the one drawn after it. Effects timed from HALT for a Spectrum appear elsewhere.
  - An OUT to the ULA also reads the RAM at the port's address, and the two bytes AND. For ports below &4000 that is the
    16K of RAM under the ROM, which can be written and never read: `POKE 254,0` silences a game's sound and border.
  - The border shows the byte as written for a T-state before the masked one.
  - The speaker follows MIC exclusive-or EAR.
  - Accepting an interrupt writes &FF at the address in I and R, so a game with its IM 2 table in RAM may lose a byte.
  - RAM starts as &FF and &00 by turns.
  - The change of colour delay with BRIGHT is not modelled.
- **The Gama's 8255**: port &1F is port A (the joystick), &3F port B, &5F port C and &7F the control register. C0 chooses
  the 32K at &8000: `OUT 127,128` then `OUT 95,1` brings in the second, `OUT 95,0` the first. The printer on its other pins
  isn't modelled, nor are the 8255's modes 1 and 2. The Didaktik 40/80 disk interface fits it; the Fuller Box doesn't,
  as its ports clash. A snapshot of a Gama holds the 48K paged in.
## The Didaktik M and Kompakt

`machine/didaktik_m.*`, `machine/ula.*`. Didaktik Skalica's own board of 1990 with Angstrem's T34VG1 gate array in place
of a ULA, and 48K. The Kompakt (1991) is the same board with a Didaktik 80's controller and a 3.5-inch drive in the case.

- **Clocks**: a 4 MHz Z80A and an 8 MHz pixel clock, so the picture is seven eighths as wide as a Spectrum's.
- **The frame is inferred.** No source found gives the T34VG1's: 256 T-states to a line (a television's 64 microseconds)
  and 312 lines, 50.08 Hz, with the interrupt and the picture's first line where a 48K has them. A program timed to the
  picture may be out by a line or two until somebody measures one.
- **Waiting**: the gate array gives the CPU one access to memory in every four T-states, all through the frame and for
  the ROM too, and to its own port. There is no floating bus.
- **Joystick**: a Kempston at any port with A7 low and A0 high.
- **The Kompakt's 8255** is at &1F, &3F, &5F and &7F, as a Gama's; its printer isn't modelled. The Didaktik 80 is always
  fitted (`disk_interface` chooses MDOS 2's board in its place). The Didaktik M takes either from the same setting.

## The Hobbit

`machine/hobbit.*`, from ajfa's driver for MAME and its notes. InterCompex's 64K Spectrum (Leningrad, 1990) at the
48K's timing, with no contention.

- **ROM**: 64K, in 16K banks: BASIC, a DOS (InterCompex's or TR-DOS), Forth or LOGO, and two halves of a "shadow" system.
  The hardware enters that by NMI, from the keys round the Spectrum's forty and at 28 addresses of the BASIC ROM, and
  leaves it at its RETN.
- **Port &0F** chooses what is in the lowest 16K (BASIC, DOS, Forth, shadow, or RAM) and reads the last key's code.
- **Two screens**: &4000, or CP/M's at &E000, by the /DTR of the network's 8251.
- **Disk**: the Beta 128's controller and ports. `.trd` and the rest, or CP/M's 80 by 2 by 5 by 1024 as a plain `.img`.
- **Ports &05 and &06** are worked out from the shadow ROM. The first has the number of the row that the program last read
  from port &FE in its top three bits, 0 for A15's and 7 for A8's. The second gives back what was last written to &FE.
  The ROM needs them to hand the extra keys to BASIC.
- **Not modelled**: the network and the printer. No dump of InterCompex's CP/M disk is known.

## The Elwro 800 Junior

`machine/elwro.*`, from MAME's driver, the two decoding PROMs' contents and the ROMs' own code. Elwro's school computer
(Wrocław, 1986): a 48K in discrete logic with 64K of RAM, two disk drives, a network and Polish letters, that also runs
CP/J, its CP/M 2.2.

- **Timing**: 3.5 MHz, 224 T-states a line and 312 lines, with no contention and no floating bus. The interrupt is held until
  the processor takes it.
- **Port &F7** pages: bit 6 puts the boot ROM at &0000 in place of BASIC's first half; bits 5 and 7 without it, RAM; where
  one alone of bits 6 and 7 is set, &2000 to &3FFF is RAM. Bit 5 moves the screen to &E000. Bit 4 makes port &FE read the
  station's number, which is 1 here.
- **A fetch from &0066 with RAM there** gets RST &18, as CP/M has a file's name at the NMI's address.
- **Keyboard**: 74 keys in 70 places. Bits 5 and 7 of the Spectrum's eight rows, and two rows more at ports &7F and &FB. DOS,
  ERA, LOAD and SAVE are wired beside 6, 7, J and S.
- **Disk**: a uPD765A at &EE and &EF, its motors, TC and reset at &F1; two 5.25-inch drives, 80 tracks, two sides, 9 sectors
  of 512 bytes. The slots are "Disk (A)" and "Disk (B)".
- **The 8255** at &DC to &DF, backwards: the joystick (a Kempston, at &1F too) and the printer, which takes a character at
  once when one is connected (`printer`). Without one, the ROM waits for it, as the machine does.
- **Starting CP/J**: CTRL gives the E cursor; ALT with DOS is then the word `CP/J`; CR. From BASIC, `LOAD *"NAME"` loads a
  program from the disk, and `LOAD ""` a Spectrum's tape.
- **Firmware**: one file of 24K, `zx.romelwro800`: BASIC's two ROMs and the boot ROM in that order.
- **Not modelled**: JUNET, the network. Its 8251 answers with nothing connected, and it raises no NMI.

## The HCs

`machine/hc.*` and `hardware/hc_disk.*`, from Alex Badea's HC-2000 for Fuse, the machines' ROMs and the documents that
[George Chirtoaca](https://sites.google.com/site/georgechirtoaca/documentation) has collected. ICE Felix (Bucharest)
made Romania's Spectrums from 1985 to 1994, in discrete logic.

| Model | What it adds |
|---|---|
| HC-85, HC-90 | A 48K with ICE Felix's BASIC. The HC-90 has fewer chips |
| HC-91 | 64K and CP/M's logic; the Spectrum+'s keys |
| HC-2000 | An HC-91 with the disk interface and a 3.5-inch drive inside, and CP/M in ROM |
| HC-91+ (HC-128) | A Spectrum 128's memory, ports and AY, with ICE Felix's 48K BASIC. The AY was an extra |

- **Timing**: nothing delays the processor and there is no floating bus. The frame is taken to be a 48K's, of 69888
  T-states, for the HC-91+ too: no measurement is known.
- **Port &7E** (A7 and A0 low; the HC-91 and HC-2000): bit 0 chooses BASIC's or CP/M's half of the EPROM; bit 1 puts RAM at
  &0000 and the EPROM's upper 8K at &E000; bit 2 locks the port until a reset; bit 3 shows the screen at &C000.
- **Ports &C5 and &C7**: a write to &C7 shows the RAM of &E000 at &C000 and takes the ROM away from &0000, so that CP/M can
  reach the RAM under the EPROM; a write to &C5 puts both back.
- **The disk interface** (`hc_interface`; an HC-2000 has it always) is an Interface 1 with a floppy controller for its
  Microdrives: an 8272 at &85 and &87, and a latch at &07 (TC, drive 1, drive 2, hold, run). Drives let go stay on for 1.7
  seconds. Its ROM has 1K of RAM at &2800, seen again at &3800. Its serial port prints (`printer`).
- **BASIC's disks**: 16 sectors of 256 bytes, 40 or 80 tracks, two sides. `CAT 1` lists one, `RUN` loads the program "run",
  `LOAD *"d";1;"name"` any other. The media tools list and extract their files; only the machine writes them.
- **CP/M 2.2** starts from BASIC with `RANDOMIZE USR 14446`. The HC-91's takes 40-track disks and the HC-2000's 80-track
  ones: each disk's loader expects its own ROM, and the other shows an empty screen.
- **Starting by itself**: a disk with "run" gets `RUN`, another its first program by name, and a CP/M disk the line above.
  The shelf gives 40-track CP/M disks to the HC-91 and the rest to the HC-2000.
- **Firmware**: `zx.romhc85`, `zx.romhc90`, `zx.romhc91`, `zx.romhc2000` (BASIC, 16K), `zx.romhc91cpm` and
  `zx.romhc2000cpm` (CP/M), `zx.hcif1` (the interface) and `zx.romhc128` (used with Sinclair's 128 ROM). MAME's version 2 of
  the HC-2000's CP/M ROM (`c2bcab23...`) is misread: it has a byte too many at the start and lacks one at the end.
- **Not modelled**: the interface's network, and the HC-88, a CP/M machine of its own.

## The Byte

`machine/pevm_byte.*`, `Byte`. The Byte (БАЙТ) of Brest's electromechanical works, Belarus, 1989 to 1995: a 48K in discrete
logic with a synthesizer, Cyrillic and a keyboard of its own. The synthesizer's place and the PROMs come from MAME; the
rest from the board's drawing, the dumps of its PROMs and the pages of zxbyte.ru.

- **Timing**: 312 lines of 224 T-states. The interrupt is on line 248 of the picture's count and lasts 33 T-states. The
  processor's clock stops for &4000-&7FFF as a 48K's does, in the same rhythm of eight, and also on every eighth line of
  the border, where the video refreshes the memory. (An M1's refresh with I at &40-&7F would be stopped too; that is not
  modelled.) Ports aren't delayed for their own sake, and nothing floats: an empty port reads &FF.
- **Ports**: &FE needs A5, A4 and A2 high and A0 low; the joystick &1F needs A4, A2 and A0 high and A6 and A5 low.
- **The synthesizer** is a KR580VI53 (Intel's 8253) at &8E, &AE and &CE, its control word at &EE, counting the processor's
  3.5 MHz (MAME gives it 2 MHz; the drawing shows the processor's clock). Its three outputs and the speaker's bit go
  through equal resistors. It hums at power-on until BASIC silences it.
- **The correcting PROMs** (`zx.bytedd66`, `zx.bytedd71`): the ROM differs from Sinclair's where its messages and letters
  are. Once something has read the joystick's port, DD66 says for each 128 bytes whether BASIC's stay or one of DD71's
  sixteen blocks stands in, and the button "Совмест." (`byte_compatible`) chooses between two sets. A reset ends it.
- **Keyboard**: the Spectrum+'s, and ПФ1 to ПФ6 (Х, Ъ, Ж, Э, Б, Ю), ЛАТ, РУС and ЛАТ/РУС on bits 5 and 7 of the half-rows. The
  ten keys for games at its right aren't on the on-screen keyboard.
- **Tapes**: as the 48K's. The factory's own ("Набор") are protected copies with Russian instructions: they ask for the
  tape to be stopped and a key pressed, then for it to be started again, so they need `Stop Tape` and `Play Tape`.
- **ROM** (`zx.rombyte`): Prusak's dump of DD72 and DD73, or MAME's `byte.rom`, an earlier version.

## The Leningrad

`machine/leningrad.*`, `Leningrad`, from its drawing. Sergey Zonov's design of 1988, a 48K in some forty plain chips that
people soldered themselves and that many later clones copied. It has no ROM of its own: Sinclair's was used, or a changed
one (`zx.rom48` in the user's folder overrides it; the Spektr BK-001's starts).

- **Ports**: A0 alone decides. Every even port reads the keyboard and the tape, every odd one the joystick, and an OUT to
  any port at all sets the border and the speaker.
- **Timing**: 312 lines of 224 T-states. The interrupt comes at the end of the picture, 120 lines before the next one,
  so the lower border is the first thing after it. Its length is a capacitor's (0.033 µF through 430 ohms), taken as 44
  T-states. The video never holds the processor, but an instruction's fetch from RAM waits for an even T-state.
- **Joystick**: its contacts open where others close; the port reads 0 at rest here, as a Kempston's.

## The KAY-1024

`machine/kay.*`, `Kay1024`, from [the board's drawing and notes](https://github.com/z00m128/kay1024). Nemo's
(St Petersburg, 1998): a 128 with 1 MB, TR-DOS and an AY.

- **Port &7FFD** (decoded by A15, A14, A1 and A0: &4001 of &C003): as the 128's, and bit 7 is bit 5 of the page. Its lock stops
  only itself.
- **Port &1FFD** (&0001 of &C003): bit 0 puts RAM page 0 at &0000, bit 3 the upper half of the ROM (the menu, with TR-DOS
  behind it), bits 4 and 7 are bits 3 and 4 of the page.
- **ROM** (`zx.romkay1024`, 64K): the EPROMs that are about have their pages in different orders, for different settings of
  a jumper; the core puts them in one order by their first bytes. The menu has TR-DOS, the hard disk's start, the two
  BASICs and a calculator. In TR-DOS 5.04T, drive C is a RAM disk: `*"C:"`, then `FORMAT "RAM"`.
- **Not modelled**: the 7 MHz turbo (&1FFD's bit 2), the IDE interface and the printer port. The interrupt's length is
  taken from the 128.

## The CoBra

`machine/cobra.*` and `hardware/cobra_disk.*`, `Cobra`. Brașov's Spectrum of the late 1980s, in discrete logic: 80K of RAM,
a board for floppies, and CP/M. From Alex Badea's work on it in his fork of Fuse, and its own programs. (The boards with
64K, whose picture is drawn from elsewhere, are not modelled.)

- **Memory**: there is no port for it. Bit 7 of the processor's R register, which a refresh puts on the bus, chooses the
  map. Up: the boot EPROM at &0000 (2K), BASIC's 16K at &4000, the RAM of &0000 at &8000 and the screen at &C000. As it
  falls, bit 6 of port &FE says what comes: high for CP/M (RAM everywhere), low for BASIC, where &0000 can't be written.
  So the boot program copies BASIC, or CP/M's loader, and lets the bit fall. Out of BASIC, bit 6 low puts another 16K of
  RAM in the screen's place, behind it.
- **The start**: a picture with a cobra, and a letter: B for BASIC (it checks eight chips and shows a square for each),
  D for the disk, C, N or F for a tape. `cobra_rom` chooses the BASIC: the disk one of 1991 ("B.DOS. by DEVIL's 13":
  `CAT`, `LOAD`, `SAVE`), Sinclair's, or OPUS 3.2 (1988: monitor, assembler, tape copier).
- **Disks**: an 8272 and a Z80 CTC. The controller's interrupt, which without DMA rises for every byte, clocks the CTC's
  channel 0, and the channels after it count the bytes and give the controller its terminal count, which ends the transfer
  once the last byte has been taken. Channel 3 counts frames, for CP/M's clock. The two drives are the controller's units 2
  and 3; the CP/Ms here take units 0 and 1 for drives of single density, so the second drive is their **D:**.
- **CP/M's disks** are laid out as the HC-2000's (80 by 2 by 9 by 512), as `.img` or TeleDisk's `.td0`. The media tools list
  them. The system draws 80 columns of four dots, in a picture 320 dots wide.
- **The wide picture** (bit 5 of port &FE, out of BASIC) is a modification of the machine that a text on the CP/M disks
  describes. The counters run on past the 256 dots, and the parts at the sides come from the screen's second 8K.
- **Not modelled**: a frame's length of its own (the 48K's is taken; nobody has written down another).

## The Profi

`machine/profi.*`, `Profi`. Condor's and Kramis's machine (Moscow, 1991 on): a 128 with 1 MB, TR-DOS, and CP/M on a picture
of 512 by 240 dots. From two open designs that run its software, the emulator Xpeccy and the FPGA board Karabas-Pro (both
MIT); where they differ, as its own ROM does.

- **Port &DFFD** (A13 and A1 low): bits 0 to 2 are bits 3 to 5 of the page, bit 3 puts that page at &4000 and page 7 at
  &C000, bit 4 puts RAM page 0 in the ROM's place and frees a locked &7FFD, bit 5 is CP/M's, bit 6 puts page 6 at &8000, and
  bit 7 is the wide picture.
- **ROM** (`zx.romprofi`, 64K): the system (menu, tests, CP/M's loader), TR-DOS, and the two BASICs. A15 is TR-DOS's
  signal and A14 &7FFD's bit 4. It starts in the system. The EPROMs that are about have their halves either way round;
  the core looks for BASIC 48. Of MAME's seven, "T-Rex" in its two orders does not start here: it copies itself over page 0,
  where it runs, as its table of pages is empty.
- **The wide picture**: the dots are in page 4 or 6 and the colours in &38 or &3A, one byte of each to eight dots, the
  even columns' &2000 above the odd ones'. Ink and paper each have a bright bit. Its 16 colours come from 256: an OUT to an
  even port with A7 low sets the one that port &FE last named, from the port's high byte, both inverted. Its crystal is of
  12 MHz where the Spectrum's is of 14, and the processor's clock comes from it as well: 3 MHz, which the ROM's own
  test measures as 0.85. (The core holds it back at the end of each instruction. Its 512 dots are shown as wide as the
  Spectrum's 256, where a real monitor has them a sixth wider.)
- **Disk controller**: at the Beta 128's ports while TR-DOS's or the system's ROM is in; in CP/M from RAM at &1F to &7F with
  the interface's own port at &BF; and with BASIC 48's ROM chosen in CP/M at &83 to &E3, with that port at &3F. Boards of
  a later make have the last also under the system's ROM, which `profi_rom` chooses with the ROM that needs it
  (`zx.rompqdos`): PQ-DOS, a system on a PC's disks.
- **CP/M's disks**: 80 by 2 by 5 by 1024, `.pro` or `.img`. The last sector of the first track is number 9, and the ROM starts
  no disk without it. The media tools list and write them.
- **Clock** (MC146818, noon on 1 January 1995 at the start, in binary) and **hard disk** (IDE, untried with a disk of its
  own): there with the controller's second set of ports.
- **Keyboard**: a PC XT's, whose controller presses the Spectrum's keys, as Karabas-Pro does. Shift is Symbol Shift, Ctrl is
  Caps Shift, and the function keys and the block of six are letters with a sixth line (bit 5). The ROM's own test
  shows each key where it is.
- **Not modelled**: the turbo of 7 MHz (later boards), the serial and parallel ports, a second sound chip and the Covox.

## The ATM Turbos

`machine/atm_turbo.*`. MicroART's machines (Moscow, 1991 on), counted in a 7 MHz clock: 448 dots by 312 lines, no
contention. The Turbo 2 and 2+ are ported from MAME; the first Turbo from its documents, as MAME has none that works.

| `machine` | | RAM | Its own |
|---|---|---|---|
| `AtmTurbo1` | ATM Turbo (v4.x, 1991) | 512K | 7 MHz by a switch (`atm_turbo`); port &FDFD for the upper pages; the address of port &FE chooses the picture and CP/M's map |
| `AtmTurbo2` | ATM Turbo 2 (v6.x, 1992) | 512K | a memory manager (any page in any window), a text mode, IDE; port &77's bit 5 doesn't switch its interrupt, as the 2+'s does |
| `AtmTurbo2Plus` | ATM Turbo 2+ (v7.x, 1993) | 1 MB | as the 2, with a microcontroller for the PC's keyboard |

- **Pictures**: the Spectrum's; 320 by 200 with a colour of 16 for every pixel; 640 by 200 with two colours to each eight;
  and 80 by 25 text (Turbo 2 on) from the character generator (`zx.atmfont`). Sixteen colours come from 64; the first
  Turbo's palette has its bits in another order, taken from what its ROM writes for the Spectrum's colours.
- **Port &77** (Turbo 2): the picture, the speed, the interrupts; its address switches the memory manager, CP/M and the
  palette. **Port &F7** puts a page in a window. Both answer only while TR-DOS's or CP/M's ROM is in.
- **Hard disk**: the Turbo 2's IDE, a `.hdf` or raw image in the "Hard disk" slot. What a game writes stays out of the
  file until it is exported, and is in the savestates.
- **Disk**: TR-DOS's as the Pentagon's, and CP/M's 800K disks (80 by 2 by 5 by 1024) as a plain `.img`. The 2+'s ROM
  starts CP/M 2.2 without a disk; the first Turbo's reads it from its system disk, of which no dump is known.
- **Keyboard**: the 2+'s controller answers its commands on port &FE by a model of its program, not by running it. Its
  clock starts at noon on 1 January 1995 and counts the machine's own frames.
- **Sound**: the AY at 1.75 MHz, the beeper and the 8-bit DAC at &FB.
- **Not modelled**: the modem and the 2+'s serial port, the analogue inputs, the hardware's vertical scroll.

## The Timex machines

| `machine` | Machine | Frame | ROM | Extras |
|---|---|---|---|---|
| `TimexTC2048` | Timex Computer 2048 (Portugal) | 69,888 T-states of 3.5 MHz, 50.08 Hz | 16K, the 48K's with seven bytes changed | Kempston port built in |
| `TimexTC2068` | Timex Computer 2068 (Portugal) | as the TC2048 | 16K HOME and 8K EXROM | cartridge connector, AY-3-8912, two joystick ports |
| `TimexTS2068` | Timex Sinclair 2068 (USA) | 58,688 T-states of 3.528 MHz (14.112 MHz / 4): 224 by 262 lines, 60.11 Hz | the same two | as the TC2068 |

**The ROMs.** A TC2068 has the TS2068's HOME ROM and EXROM unchanged: Fuse's sets for the two machines are the same
bytes, and both start with Timex Computer Corp.'s copyright line. The Polish Unipolbrit 2086 is a TC2068 whose HOME ROM differs
in 52 bytes; it is accepted in the HOME ROM's place (`zx.romts2068home`). None of them may be distributed.

**The SCLD** takes the ULA's place (`machine/timex.*`, `machine/ula.*`):

- **Port &FF** (read and write): bits 0-2 the picture, 3-5 the ink of the 512-pixel mode (its paper and the border are
  the complement, all bright), 6 holds the frame interrupt off, 7 picks the bank the next port switches in.
- **Port &F4**: a bit for each 8K of the address space, 0 for the machine's own (HOME) memory and 1 for the DOCK (the
  cartridge) or the EXROM.
- **Pictures**: 0 the Spectrum's; 1 the second one at &6000; 2 the 8 by 1 colour mode, with an attribute at &6000 for
  each bitmap byte; 6 the 512 by 192 one, with alternate columns from the two files. The picture is always drawn two
  pixels to a Spectrum pixel, so a program may change mode in mid-frame. The TS2068's pixels are 0.87 as wide as they
  are high on an NTSC set.
- **ULAplus**: when fitted, the Spectrum and 8 by 1 modes use the 64-colour attribute palette, and the second screen
  uses it too. The 512-pixel mode's colours are unchanged.
- **Timing**: contention is the 48K's pattern over &4000-&7FFF, whichever bank is there. The first pixel comes at
  T-state 14,321 on the PAL machines and 9,169 on the TS2068 (Fuse's figures). There is no floating bus.

**The 2068s' AY** is at &F5 (register) and &F6 (data). Reading its port A with A8 or A9 high gives the left or right
joystick, active low: the "Timex 2068, left port" and "right port" joystick types.

**Cartridges** (`.dck`, the "Timex Command Cartridge" slot): the DOCK bank and any chunks of the EXROM and HOME banks
the image replaces, RAM included. Putting one in switches the machine off and on. `[zx][timex]` starts Gyruss, Hungry
Horace, Androids, Crazy Bugs!, Penetrator and Shadow of the Unicorn (machine-code, BASIC and 64K cartridges).

**Tapes** load at their own speed through the EXROM's loader, which flash loading traps at &0111. `.z80`, `.sna` and
`.szx` snapshots keep the machine and its two registers.

**Not there**: the Timex FDD 3 and 3000 disk systems, the TS2040 printer beyond what the ZX Printer option covers, and
the bus expansion unit. TurboSound and the Spectrum's disk interfaces are not offered on these machines. The
contention figures are Fuse's and have not been checked against hardware here.

Sources: the TS2068 Technical Manual, Fuse (GPL-2.0-or-later) and libspectrum's timings.

## Open items


