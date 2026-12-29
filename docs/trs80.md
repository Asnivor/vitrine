# The TRS-80 Model I, Model III and Model 4 core

**Status (2026-12-22):** the [Model 4 and 4P](#the-model-4-and-4p) boot TRSDOS 6 and list its disk, and the Model 4
starts its Model III BASIC from ROM.

**Status (2026-12-13):** the Model I and Model III are working. All three models boot to BASIC (local firmware) and answer
`PRINT 6*7`; the Model I boots TRSDOS 2.1 from a JV3 image and lists a directory; the Model III boots TRSDOS 1.3
from a DMK; a BASIC tape loads with `CLOAD`, accelerated and in real time to the same memory, and recorded tapes
load by name with `CLOAD"T"`; `/CMD` programs
quickload; the FD1771 (Model I) and FD1793 (Model III) controllers run the disks. A game from a disk image and the
ROM's `SYSTEM` loader are not yet verified (open items below), and the picture is drawn directly rather than
through the shared CRT monitor.

## The machines

| `model` | Machine | RAM | ROM | Interrupts | Disks | Cassette |
|---|---|---|---|---|---|---|
| `LevelI` | Model I, Level I BASIC | 4K | 4K (`trs80_level1.rom`) | none | none | 250 baud |
| `LevelII` (default) | Model I, Level II BASIC | 16K; 48K with the Expansion Interface | 12K (three 4K ROMs) | 40 Hz from the EI (25 ms) | FD1771 with the EI | 500 baud |
| `ModelIII` | Model III | 48K | 8K + 4K + 2K | 30 Hz; cassette edges on E0/E4; FDC on NMI | FD1793, one or two 5.25" drives | 500 or 1500 baud |
| `Model4` | Model 4 | 64K or 128K | 14K (the Model III's BASIC) | the Model III's | FD1793, one or two double-sided 5.25" drives | 500 or 1500 baud |
| `Model4P` | Model 4P, the portable | 64K or 128K | 4K boot ROM | the Model III's | the Model 4's | none |

The Z80 runs at 1.774083 MHz (Model I, the 10.6445 MHz master / 6) or 2.02752 MHz (Model III, 20.2752 MHz / 10).
The frames are 29,568 and 33,792 CPU cycles; the picture is 60 Hz (Model I 10.6445 MHz / 672 dots / 264 lines;
Model III 12.672 MHz / 800 / 264).

## The hardware as emulated

- **Memory.** The ROM at &0000; the keyboard at &3800-&3BFF (read only, the address's low bits select scan rows);
  the 1K video RAM at &3C00-&3FFF; RAM from &4000 (4K, 16K or 48K); on the Model III the printer's status and data
  at &37E8-&37E9 sit over the ROM. Addresses with nothing behind them read &FF.
- **The display.** 64 x 16 cells of 6 x 12 dots on the Model I and 8 x 12 on the Model III; the 32-column mode uses
  every other cell. A code with bit 7 set is a block graphic (2 x 3 on the Model I, 2 x 2 on the Model III); the
  Model I Level II decodes seven bits, so a code below &20 shows the glyph &40 above it. The Model I drops the
  descenders of g, j, p, q, y, the comma and the semicolon two rows (MAME's tables). White on black; the stock
  character generator has no lower-case *keyboard* (the ROM only ever makes upper-case letters).
- **The keyboard.** The scanned matrix of the 53-key Model I (rows 0-7, active high): @ A-G; H-O; P-W; X-Z and the
  arrows' second contacts; 0-7; 8, 9, : ; , - . /; ENTER CLEAR BREAK ↑ ↓ ← → SPACE; SHIFT. The arrows close their
  row-6 contact and the row-3 one, as the same key is wired to both. The Model III adds its numeric keypad's keys
  (in parallel with the main ones) and its own machine code reads the same rows.
- **The cassette port (&FF).** Bits 0-1 are the output, bit 2 the Model I's motor relay, bit 3 the 32-column mode,
  bit 6 its inverse, bit 7 the input latch. The input sets on a falling edge and is cleared by a write, exactly as
  the ROM's 500-baud reader expects. A game's sound is made by toggling bits 0-1 while the relay is off; that goes
  to `StereoSynth` as the machine's speaker.
- **The Model III's ports.** E0 the interrupt mask and status, E4 the NMI mask and status, E8-EB the UART (present
  but unconnected), EC the hardware latch (motor, 32-column mode, alternate character set), F0-F3 the FD1793,
  F4 the drive/side/density select (and bit 6, the /WAIT that paces the boot ROM's byte reads), F8 the printer.
- **The Expansion Interface.** The 37E0 latch (drive one-hot, side), the 1771 at 37EC-37EF (its registers direct,
  unlike MAME's inverted bus: the ROM's own cold start writes ordinary WD commands), the printer at 37E8. The
  ROM's cold-start test at &0696 reads the controller's status: with no disk the bus is pulled high (&FF) and BASIC
  starts; with a disk in drive 0 the status is not &FF and the ROM's own NMI loader reads sector 0 to &4200 and
  jumps. The drive-select latch powers up with drive 0 selected, as that test needs.
- **Interrupts.** Model I: the EI's 25 ms timer sets bit 7 of the 37E0 status; the FDC's INTRQ sets bit 6; both hold
  the Z80's INT until the status is read. Model III: the 30 Hz timer is bit 2 of E0 (gated by the mask), the fast
  cassette's falling and rising edges are bits 1 and 0, and the FDC's INTRQ is an NMI (E4 bit 7). The 1500-baud
  loader's /WAIT on F4 bit 6 is modelled, which keeps its two `INI`s a byte apart.

## The Model 4 and 4P

From Radio Shack's *Model 4/4P Technical Reference Manual*, whose section numbers are given here, and MAME's
`trs80m3.cpp`.

- **Clock.** 2.02752 MHz as a Model III, 4.05504 MHz with bit 6 of port EC. The core counts time in the fast clock. The
  Model 4 (not the 4P) stretches two T-states of every opcode fetch at 4 MHz (figure 3-3), and video RAM accesses have a
  wait state while port EC bit 5 asks for them (figure 3-5).
- **Port 84, the options register** (3.1.4). Bits 0-1 choose one of four memory maps, bit 2 the 80 x 24 screen, bit 3
  reverse video for codes with bit 7 set, bits 4-6 the second 64K's banks and bit 7 the half of the video RAM seen at
  &3C00.

  | Map | &0000-&3FFF | &4000-&FFFF |
  |---|---|---|
  | I | the Model III's: ROM, keyboard at &3800, 1K of video at &3C00 | RAM |
  | II | RAM, with the keyboard and video as in map I | RAM |
  | III | RAM | RAM, with the keyboard at &F400 and all 2K of video at &F800 |
  | IV | RAM | RAM |

- **128K** (`model4_memory`). Either 32K half of the CPU's space can be either half of the second 64K.
- **Display.** 64 x 16 is the Model III's picture; 80 x 24 has 8 x 10 cells. Both have the same frame, 60 Hz. The CRTC's
  start address can be written.
- **Interrupt.** The timer is the picture's: 60 Hz at 4 MHz, 30 Hz at 2 MHz.
- **Sound.** Port 90 bit 0 drives the sound board's transducer.
- **Keyboard.** CTRL, CAPS, F1-F3 and a second SHIFT of its own on the Model III's row 7.
- **Disk.** The Model III's controller. The Model 4's /WAIT lets go by itself after 1024 us. The drives turn at 299 rpm:
  at exactly 300 a turn is twelve frames, and TRSDOS 6, which waits for a sector's first byte with interrupts on, could
  lose that byte to the same interrupt in every retry. It did, in `DIR` on the 4P. A real drive (300 rpm within 1.5%)
  is never locked to the picture.
- **High-resolution board** (`graphics_board`; the Model 4P Service Manual, 5.6.1): 32K of its own, 128 bytes by 256
  lines. Port 80 is the X register, 81 Y, 82 the byte there and 83 the options: bit 0 shows the board's picture, bits 2
  and 3 count X and Y down instead of up, bits 4 and 5 hold them still on a read and 6 and 7 on a write. Ports 8C and 8D
  scroll the picture by bytes and lines. Without mixing it is 640 x 240 whatever the text's mode; with port 8E bit 0 set
  it is mixed with the text, and is 512 x 192 in 64 columns. Bit 1's wait states are not modelled. Tried with Tandy's
  `HRGTEST/CMD` and BASICG 1.01, and Lode Runner (tcdev's conversion).
- **The 4P** has no BASIC and no cassette port. Its boot ROM, switched by port 9C over the RAM below &1000, starts the
  disk. Map I's lower 16K is RAM that cannot be written, where a Model III disk's loader puts the Model III ROMs.
  They come from the file `MODELA/III`. Hold F3 and P at the start with a disk that has it, such as Misosys's LS-DOS
  6.3.1H: the ROM loads them, asks for the disks to be switched, and starts the Model III disk at Enter. TRSDOS 1.3 was
  seen to start that way. Without P it starts the same disk again.

The local `trs80m4p_loader_hack.rom` (504 bytes) is not a dump of any Tandy chip, so it is not declared.

### Open points

- The hard disk and the RS-232C port are not built.
- Whether the 4P's gate-array board stretches its opcode fetches is not said in the manual; the core does not.

## The Video Genie, the Genie I and II and the HT-1080Z

EACA of Hong Kong built Model I compatibles from 1980: the Video Genie (Europe), sold as Dick Smith's System 80
(Australia and New Zealand) and the PMC-80 (North America). They run the Model I's software, with these differences:

| | Model I | Video Genie | Genie I | Genie II | HT-1080Z |
|---|---|---|---|---|---|
| `model` | `LevelII` | `VideoGenie` | `GenieI` | `GenieII` | `HT1080Z`, `HT1080Z2` |
| Year | 1978 | 1980 | 1982 | 1981 | 1983, 1984 |
| ROM at &3000 | none | none | 2K: keyboard and cursor routines, monitor | as the Genie I | as the Genie I; Series II's has Hungarian letters |
| Lower case | not in the ROM | no (seven video RAMs) | yes | yes | yes |
| Cassettes | one (two with the EI) | built-in deck and a socket | the same | one socket | built-in deck and a socket |
| Keys | 53 | 53, with ESC, CTRL, BACK SPACE and TAB for the arrows | arrows | arrows, F1 to F4 and a keypad | arrows |
| Sound | cassette port | cassette port | cassette port, own speaker | cassette port | and an AY-3-8910 |

As emulated:

- **The BASIC ROM** is Level II with EACA's changes: it asks `READY?` where the Model I asks `MEMORY SIZE?`, prints
  through port &FD and selects the cassette through port &FE.
- **Clock and picture**: 10.48 MHz / 6 with 312 lines (49.98 Hz), or `television` = `60`: the service manual's
  10.6445 MHz / 6 with 264 lines (60 Hz). The HT-1080Z is 50 Hz only.
- **32 columns** can't be chosen by a program (port &FF bit 3 only reads back; `CHR$(23)` leaves narrow letters with
  spaces between them). The **Video Cut** switch enlarges the left half of the screen and **PAGE**, held, the right.
- **Ports**: &FF as the Model I's; &FE bit 4 the cassette (0 the built-in deck, 1 the socket); &FD the printer (bit 7
  busy, 6 out of paper, 5 selected, 4 high). &F8 and &F9 are the RS-232 board's, which isn't fitted.
- **Reset** is an NMI: the ROM's routine at &0066 starts BASIC again with the program kept, or the disk.
- **The EG3014 Expander** (`expansion_interface`): 32K, the 25 ms interrupt, the FD1771, and a printer at &37E8 too.
- **The video RAM of 1980** has no bit 6; it reads back as the Model I's did, set for the codes &00 to &1F.
- **The HT-1080Z's AY-3-8910**: the register number at port &1F, its data at &1E. No source gives its clock; the CPU's
  1.7467 MHz is used (MAME guesses 1.5 MHz), so tunes may be off by a constant pitch.
- **`Tape 2`** is the second cassette: `CLOAD#-2,` and `CSAVE#-2,"A"`.

The Genie I's extension ROM is started from BASIC with `SYSTEM`: `/12288` for the keyboard routine and flashing cursor,
`/12294` the keyboard only, `/12710` the monitor (B, D, M, G and R).

Not modelled: the first cases, whose keyboards lacked CLEAR and the right arrow; the German TCS character generator;
the RS-232 board; the HT-1080Z/64, whose memory switching is not documented.

Sources: EACA's *Video Genie System Service Manual* (1980) and the EG3014 Expander's manual; Terry Stewart's System 80
pages (classic-computers.org.nz) for the models and their keys; MAME's `trs80.cpp`, `trs80_m.cpp` and `trs80_v.cpp`; and a
comparison of the ROMs.

## The LNW80

LNW Research's machine of 1981 (`model` = `LNW80`): Level II BASIC, 48K, and what the Model I has in its Expansion
Interface on the board. Its extras, from its technical and operations manuals:

- **Clock**: 16 MHz / 4 (HIGH) or / 9 (LOW, the Model I's speed), by the **HIGH/LOW** key (`Key High Low`); `lnw80_speed`
  says where it stands at the start. Time is counted in ticks of 16 MHz. At HIGH a read of the ROM or an access to the
  video memories takes one wait state (the manual says one or two for video). Tapes are 500 baud at LOW and 1000 at
  HIGH, so a Model I tape needs LOW.
- **AUTO**: a disk access drops the clock to LOW for the time of a one-shot. The manual doesn't give it; a second is used.
- **Port &FE** (read and write): bit 0 reverses the picture, bit 1 hi-res, bit 2 colour, bit 3 puts the graphics RAM
  (16K of six bits) at &0000-&3FFF in place of the ROM, keyboard, video RAM and disk registers.
- **Modes**: 0 text and block graphics; 1 480 x 192 dots with the text over the first 64 columns; 2 128 x 192 blocks of
  eight colours where the text screen is lit; 3 480 x 192 dots with each cell's two colours in the text RAM. The
  colours are the RGB socket's. The picture is always 480 dots wide, so 64 columns of text stand to the left.
- **Graphics RAM**: scan line (0-11) x &400 + text row x &40 + column for columns 0-63; columns 64-79 are in &3000-&3FFF.
- **Disks**: an FD1771 and an FD1791 (the LNDoubler): writing &FE to &37EC picks single density, &FF double. They are one
  chip here, so they share their registers. The 8-inch drives and their wait logic aren't modelled.
- **Reset** is an NMI, as on the Genie. BREAK held at power-on or reset goes to BASIC rather than the disk.

Not modelled: the RS-232 port, CAPS LOCK (a contact that programs sense; no source says where), the second cassette and
the colours of the composite output. The Brazilian Multix Compacto, a copy, isn't offered.

## The Aster CT-80

The Dutch machine of 1982 (`model` = `CT80`): a Model I with 64K, a clock of 1.77 or 3.55 MHz, 80-track double-sided
drives and a second memory map with an 80 x 25 picture, for CP/M. Its ROM is the Model I's BASIC, saying `Himem` for
`MEMORY SIZE?` and `Basic ready` for `READY`, with a 2K boot ROM.

- **Port &FE**, the machine's own latch: bit 0 the fast clock, bit 1 the boot ROM at &0000 (as after a reset), bit 2 RAM
  there in place of BASIC, bit 3 the CP/M map, bit 4 clear for HALT to make an NMI, bit 5 RAM throughout. Time is counted
  in the fast clock.
- **Maps**: the Model I's, with 2K of boot ROM at &3000; and CP/M's, with all of that &BC00 higher (the ROM at &EC00, the
  disk's registers at &F3E0, the keyboard at &F400, 2K of video RAM at &F800). RAM is under both.
- **Picture**: an MC6845 at ports &FC (register number) and &FD, 8 x 12 characters from an 8K generator with two sets, and a
  dot clock for each of two widths. Port &FC's bit 4 picks 80 columns and the CP/M set, bit 5 64 columns and the TRS-80's;
  bit 6 turns the deglitcher on and bit 7 off. The deglitcher makes the processor wait for a line's end. Fred Jan Kraan's
  notes give bits 4 and 5 the other way about; the boot ROM and the CP/M disk agree on this one.
- **Disks**: the Model I's registers with an FD1771 and an FD1793; a write of &F8 or more to &37EC picks one by its bit 0,
  or &37E0's bit 7 lets bit 5 do so. They are one chip here. The side is &37E0's bit 3. The CP/M disks have 18 sectors of
  256 bytes, double density, on both sides of 80 tracks.
- **RAM disk** (`ct80_ram_disk`): 512K, ports &D2-&D7 its address and &D0/&D1 its data. The CP/M that survives (BIOS 3.1,
  1990) needs it, and stops with "No SSD available" without.
- **Keyboard**: the Model I's matrix with \[ \\ \] ^ on row 3 and ESC, F1-F4 and CTRL on row 7. LOCK is a switch in the
  keyboard that presses SHIFT with a letter (`Key Shift Lock`).

Not modelled: the snow without the deglitcher, the second cassette, the UART, 8-inch drives and the interrupt that some
keyboards make. TAB and DEL are taken to be a second right arrow and the underscore; the blank key by the 1 is left out.

Sources: [Fred Jan Kraan's CT-80 pages](https://electrickery.nl/comp/aster/) (the boards, ports, maps and ROMs), the boot
ROM and CP/M's BIOS themselves, and HomeComputerMuseum's photographs for the keyboard.

## The Lobo MAX-80

Lobo Systems of California's machine of 1982 (`model` = `MAX80`): a keyboard case with a Z80B at 5.07 MHz and 128K. It has
the TRS-80's keyboard matrix and runs LDOS, but none of the Model I's circuits, so it is a class of its own
(`max80.cpp`). It has no BASIC and no cassette port: it starts from an LDOS or CP/M disk made for it.

- **Memory**: four 32K chunks, one for each half of the address space, picked by the PIO's port A. The devices, the
  keyboard, half the video RAM and a swapped 1K are in one 4K block, which the video latch (&x7DC) puts at any of sixteen
  places. The swapped 1K is the 512-byte boot ROM, RAM, the other half of the video RAM or the character RAM. The RAM
  that shows through the block, and the copies of what the latches were sent, are always in bank A, in whichever half of it
  the PIO has at that address; CP/M 3 relies on this.
- **Picture**: a 6845 with a fixed character clock of 1.9 MHz and characters drawn in RAM: 128 of 8 lines and 64 of 16.
  LDOS sets 64 or 80 columns, CP/M 80 x 24. A latch bit doubles the width. 768 x 240 dots are shown, once a frame.
- **Disks**: an MB8876 (a WD1791 with an inverted bus) for two drives of either size. The disk says which: 8-inch at
  500 kbit/s and 360 rpm, else 5.25-inch, whose motors run for three seconds after the last use. The boot ROM asks the
  machine's switches what to start from; `max80_boot` sets them, or follows the disk in the first drive. IMD, TD0, HFE, DMK
  and JV3 images are read, and written disks are saved as IMD.
- **Clock**: an MSM5832 on the PIO, which starts at `max80_clock` and runs on the machine's time.
- **The rest**: an interrupt 61 times a second, a beeper (a write sounds 2 kHz for a fifteenth of a second), a printer
  port, and a Z80 SIO with two baud rates and nothing plugged in.
- **Keyboard**: the TRS-80's matrix, active high, with row 7 for SHIFT, F1-F4, ESC and CTRL. The keypad's digits are the
  main keys' contacts.

Not modelled: the hard disk interface (UVC and SASI), wait states of the slow RAM at &x700, the jumper that makes HALT an
NMI, and drives 2 and 3. It has no launcher card: Commons has no photograph of one, and no other machine has its case.

Sources: Lobo's Technical Reference Manual, Operation Manual and schematics, and the source of its boot ROM 1.3 and CP/M 3
(all on [Tim Mann's](https://www.tim-mann.org/max80.html) and Lobo collectors' pages); MAME's `max80.cpp` (BSD-3-Clause,
Robbbert) for the matrix. The key rows are from photographs.

## The EACA Genie III

EACA's business machine of 1982 (`model` = `GenieIII`), sold in Germany by Trommeschläger: a Z80A at 4 MHz with 64K, a
6845, two 80-track drives, a serial and a printer port and a clock with a battery. It has the TRS-80's keyboard and disk
registers at their addresses and little else of it, so it is a class of its own (`genie3.cpp`). There is no BASIC in ROM:
it starts from a disk made for it. Without one the screen stays dark until a disk is put in.

- **Memory**: RAM everywhere, over which port &FA lays the 2K boot ROM, the video RAM (&3C00, and 1K more at &4000 with the
  characters' RAM at &4400) and the devices (&37E0 to &3BFF). Writes under the ROM and the keyboard go to the RAM.
- **Picture**: 64 or 80 columns in green, by the 6845. Codes &80 to &BF are blocks of two by three, &C0 to &FF 64 characters
  that programs draw. In the inverse mode (port &F5) the top bit turns light into dark instead.
- **Disks**: an MB8876, whose inverted bus the board turns back, so programs see it as usual. A command of &F8 or more sets
  the density, and a sector number with its top bit the chip's clock. The motors run for three seconds after the last
  selection.
- **Interrupts**: a 25 ms heartbeat, which also holds the clock chip still for two thirds of the time, and the disk
  controller's. Reading &37E0 answers the heartbeat.
- **Clock**: an MSM5832 on ports &E0 and &E1, which starts at `max80_clock` and runs on the machine's time.
- **Sound**: each access to &3860 pulls the loudspeaker. How long a pull lasts isn't documented. The boot ROM's beep makes
  eight, 35 T-states apart, and rests as long, so a pull is taken as 40 T-states, which joins the eight.
- **Keyboard**: German, 11 rows, with F1 to F8 and a keypad. RESET is the processor's NMI.

Not modelled: a serial device (the 8250 has nothing plugged in), 8-inch drives and drives 2 and 3. The Genie IIIs, a later
machine by Trommeschläger alone with other circuits, is not this one. It has no launcher card: Commons has no photograph.

Source: MAME's `genie3.cpp` (BSD-3-Clause, Dirk Best, commit 774a180df2b6), and the boot ROM itself for the beep.

## References and licences

- Radio Shack, *TRS-80 Model 4/4P Technical Reference Manual* (Tandy, 1983-85) for everything in the section above.

- Radio Shack, *TRS-80 Micro Computer Technical Reference Handbook* (2nd edition, 1982; local copy) for the Model I's
  memory map, keyboard matrix, video and cassette port.
- Radio Shack, *Model III Technical Reference Manual* (1981; local copy) for the ports, the FD1793 wiring, the video
  and the drive mechanism.
- MAME's `trs80.cpp`, `trs80_m.cpp`, `trs80_v.cpp`, `trs80_quik.cpp`, `trs80m3.cpp`, `trs80m3_m.cpp`,
  `trs80m3_v.cpp`, `trs_cas.cpp`, `trs80_dsk.cpp` and `dmk_dsk.cpp` (all BSD-3-Clause): ported for the wiring,
  the memory map, the display, the cassette signal, the quickload and the disk formats. See
  `THIRD-PARTY-NOTICES.md` and `licenses/MAME-trs80-BSD-3-Clause.txt`; the files that carry the port keep MAME's
  notice and a `Derived from:` line.
- The FD1771 variant of the shared WD1772 controller is written from the WD177X datasheet; MAME's `wd_fdc.cpp`
  behaviour is the reference for READY (bit 7 is NOT READY), FM-only operation and the 1770 step rates.
- The disk formats are rebuilt as flux through the shared FM/MFM track builders, so the controllers find ordinary
  address marks and CRCs.

## Firmware

All declared, all local-only (never committed). Checked with `sha1sum`.

| id | File | Size | SHA-1 |
|---|---|---|---|
| `trs80.level1` | `trs80_level1.rom` | 4096 | `20d75478fbf42214381e05b14f57072f3970f765` |
| `trs80.l2a` | `trs80l2_rom-a.z1` | 4096 | `e8f8f6a4460a6f6755873580be6ff70cebe14969` |
| `trs80.l2b` | `trs80l2_rom-b.z2` | 4096 | `43c538ca77623af6417474ca5b95fb94205500c1` |
| `trs80.l2c` | `trs80l2_rom-c.z3` | 4096 | `1e1abcfb5b02d4567cf6a81ffc35318723442369` |
| `trs80.chargen` | `trs80l2_mcm6670p.z29` | 1024 | `0d2cd4197d54e2e872b515bbfdaa98efe502eda7` |
| `trs80.m3a` | `trs80m3_8041364.u104` | 8192 | `257cea6b9b46912d4681251019ec2b84f1b95fc8` |
| `trs80.m3b` | `trs80m3_8040332.u105` | 4096 | `ec0a19d4b72f71e51965de63250009c3c4e4cab3` |
| `trs80.m3c` | `trs80m3_8040316c.u106` | 2048 | `6f395bba822d39d3cd2b73c8ea25aab4c4c26da7` |
| `trs80.m3chargen` | `trs80m3_8044316a.u36` | 2048 | `c52ee41439bd5e57c3b113ebfd61c951e2af4446` |

The Model 4 uses `trs80.m4` (`trs80m4.rom`, 14336 bytes, `752555fdd0ff23abc9f35c6e03d9d9b4c0e9677b`) with
`trs80.m3chargen`, and the 4P `trs80.m4pboot` (`trs80m4p_8075332.u69`, 4096, `6393396eaa10a84b9e9f0cf5930aba73defc5c52`)
and `trs80.m4pchargen` (`trs80m4p_8049007.u103`, 2048, `c9426ab2b2aa5380dc97a7b9c048ccd1bbde92ca`). The other models' are
in [firmware.md](firmware.md).

Acceptable alternates are declared too: the R/S Level II ROMs (`0e63fc11…`, `2a38e0a2…`, `6279f6a6…`), the Model III
ROM C rev B (`297dca75…`) and Network III v2 (`bef621e5…`), and the Model III Level I ROM (`f823ab6c…`, declared but
not yet used by a model).

## Controls

The 53 keys are named by their legends: `Key @`, `Key A`…`Key Z`, `Key 0`…`Key 9`, `Key Colon`, `Key Semicolon`,
`Key Comma`, `Key Minus`, `Key Period`, `Key Slash`, `Key Enter`, `Key Clear`, `Key Break`, `Key Up`, `Key Down`,
`Key Left`, `Key Right`, `Key Space`, `Key Shift`, `Key Underscore`; the tape's `Play Tape`, `Stop Tape`,
`RTZ Tape`, `Next Tape Block`, `Prev Tape Block`, `Record Tape`; and `Reset`/`Power`. The on-screen keyboard
(`.osk.trs80`) is the Model I's alphabetical layout with the machine's legends; the Model III adds its keypad row.
The default bindings type letters, digits and the punctuation; BREAK is End, CLEAR is Home, ENTER is Return, the
arrows are the PC's, and LEFT also takes Backspace.

## Settings

Sync settings: `model` (`LevelI`, `LevelII`, `ModelIII`, `Model4`, `Model4P`), `model4_memory` (`64`, `128`), `graphics_board`, `expansion_interface` (Model I: 48K, the timer, the
printer and the disks), `disk_drives` (`None`, `1`, `2`), `accelerate_loaders`, `auto_tape` (the motor line runs the
deck), `meritum_clock` (`1.67`, `2.5`) and `printer`. Cosmetic: `volume` (the cassette-port speaker).

## Media

- **Tape**: `.cas` (MAME's `trs_cas.cpp` signal, both the slow and the fast formats), and WAV/CSW through the shared
  tape framework. The deck is the shared `TapeDeck`; the ROM's motor relay drives it, and the loader's edge-wait and
  its two fixed `DJNZ` delays are accelerated (the tape moves on, the passes are accounted for, and the edge is
  still read from the signal): `CLOAD Magazine 79-06` loads to the same memory in 209 frames accelerated and 1,431
  in real time. Tapes recorded on the deck are written back as CSW.
- **Tapes of a real Meritum**: a jumper on the board sets the processor to 1.67 or 2.5 MHz. The recordings found
  (oldcomputer.info) were made at 1.67, which is the default; at 2.5 the ROM's delays are too short for them. A recording
  whose pulses are upside down, as some cards and decks leave them, is turned over when it is put in.
- **Programs**: `.cmd` load modules (`01` data, `02` transfer address, any other record a comment), loaded into RAM
  and entered at the transfer address. *Space Raiders* reaches its title screen; *3-D Tic-Tac-Toe* runs. Programs
  that call TRSDOS's own loader (RST 28/20) need the DOS.
- **Data marks**: the Model I's FD1771 tells four apart, and TRSDOS marks its directory with &FA. JV1 and JV3 images
  give that mark to a Model I and &F8 to the later models, whose controller can't tell &FA from ordinary data. A DMK
  has its own marks.
- **Disks**: JV1 (raw single-density sectors), JV3 (the descriptor table) and DMK (the track dump, single and double
  density), rebuilt as flux through the shared FM/MFM builders; 5.25" single-sided drives; drive sounds'
  `DriveActivity` is "5.25inch". A written disk is saved back as JV1 when its tracks are the single-density
  ten-sector layout, else as a DSK when the shared writer can.

## Tests and results

`src/cores/trs80/tests/trs80_tests.cpp` (tag `[trs80]`, local-firmware tests also `[local]`), `[wd1771]` for the
new controller variant:

- every model boots to BASIC and `PRINT 6*7` shows 42;
- the frame rate is 60 Hz;
- a run is deterministic and a savestate halfway replays it;
- the keyboard's keys are all controller buttons, and the on-screen keyboard's are too;
- the cassette-port speaker makes sound;
- `CLOAD` loads a BASIC tape, accelerated as in real time (same RAM hash, fewer frames);
- a BASIC SAVE to a blank tape loads back on a fresh machine with `CLOAD`, finds it by name with `CLOAD"T"` (`RUN`
  shows 42) and skips it with `CLOAD"X"`, on Level II and the Model III;
- a `/CMD` program quickloads;
- the Model I boots TRSDOS 2.1 from a JV3 and lists its files;
- the Model III boots TRSDOS 1.3 from a DMK;
- the Model 4 (`model4_tests.cpp`, tag `[model4]`): BASIC and a typed line, the four maps, 128K, 80 x 24 and reverse
  video, both clocks and the timer, the sound port's pitch, TRSDOS 6 booting and `DIR` on the Model 4 and the 4P,
  savestates and determinism; a hidden survey, `[.trs80m4survey]`, runs every local Model 4 disk;
- the FD1771's step rates, FM-only operation, ignored side bit and READY behaviour.

The `[allcores]` debugger test, `[testcore]` and the `[floppy]` device suite (114 cases) pass. The full ctest run (1,202 cases) was attempted but is too slow on this shared machine to finish here; the suites touching this work were run in one process instead (see the progress log).

- the Lobo MAX-80 (`max80_tests.cpp`, tag `[max80]`): CP/M 3 from an 8-inch disk, LDOS from a 5.25-inch one, the start
  with no disk, the keys and a replay. By hand (2026-12-24): CP/M 2.2 and CP/M 3 with `DIR`, LDOS 5.1.3 with `DIR` and
  `COPY`, the beep measured at 2,000 Hz for 66 ms, and a savestate from the middle of CP/M 3's start. The disks
  `cpm302.imd` and `cpm32.imd` have an empty boot sector and are for a running system;
- the Genie III (`genie3_tests.cpp`, tag `[genie3]`): CP/M 2.2 and its `DIR`, G-DOS 2.1 and 2.4 to their prompts, a disk
  put in after the start, and the keys;
- the Aster CT-80 (`ct80_tests.cpp`, tag `[ct80]`): BASIC, a Model I tape, both pictures, the deglitcher, HALT, CP/M and
  its `DIR`, savestates. By hand: CP/M's `STAT`, `ERA`, `SAVE` and drive B, and a tape with the typed start.

## Open items

- ~~**Loading by name**~~ (resolved 2026-12-21): a tape the TRS-80 records loads back with a plain `CLOAD`, by
  name with `CLOAD"T"` on Level II and the Model III, and `CLOAD"X"` skips it. The Level II ROM parses the quoted
  name and sets up the load between its A5 sync and its first D3 header pulse (about 2.1 ms), so the first header
  bit's data pulse arrived just before the ROM reset the cassette input latch at &024C. The core cleared the latch
  on every write to port &FF, so that reset erased the pulse: the ROM read the first D3 as &53, missed the header
  and searched on through the program. On the machine the input detector holds the latch's set input through the
  audio pulse, so the short OUTSIG* reset cannot clear it; the core now keeps the latch set for the two-phase
  pulse that produced the recorded high run. The recorded bytes and pulse lengths were otherwise the ROM's own
  CSAVE (A5, D3 D3 D3, `T`, and ~128 us high with ~1.89 ms between zero-bit pulses), and a real `.cas` tape loads
  by name too.
- **Disk programs** (resolved at review, 2026-12-13): TRSDOS's file loader works (Disk BASIC loads from the TRSDOS
  2.1 disk, tested). The AIGAMES disks that failed are LDOS/NEWDOS-format data disks (32-byte directory entries, no
  system), which TRSDOS 2.1 itself reports as "DIRECTORY READ ERROR"; they need their own DOS.
- **`SYSTEM`** (resolved at review): the ROM's loader loads machine-language tapes and `/` runs them (Armored Patrol,
  tested); the earlier failure was the tapes tried, not the loader.
- **`crt_monitor`**: the picture is drawn straight from the video RAM (white on black, 366/436 virtual height for the
  right aspect) rather than through the shared beam; its signal would be the next step.
- **The printer** (`printer`) keeps what it is sent and is always ready: status &3F, which every Level II ROM's LPRINT
  waits for (&05D1 wants the top four bits to be 3). Until 2026-12-23 the Radio Shack models gave &7F, out of paper, and
  LPRINT hung.
- **The Model III's UART** is a stub: it reads as empty and its registers are ignored.
- **The Model I's drives** turn at exactly 300 rpm, eight of its 25 ms interrupts to a turn, so a disk could lose the same
  bytes in every retry. The Genies' and the LNW80's turn at 299 rpm for that reason, as the Model 4's do.
- **The Model III's 1500-baud cassette** (resolved 2026-12-13): CLOAD at high speed loads fast `.cas` tapes (tested).
  The signal builder had put a cell of silence after the 7F sync, as the slow format needs after its A5; on a fast
  tape that broke the bits' run. The fast loader is not accelerated.
- **The Model III Level I ROM** and its alternate character set are not modelled.
- **The Model 4**: see its own [open points](#open-points).
- **Lower case**: the machine displays the stock generator's glyphs; a lower-case modification's ROM is not in the
  local set.

## Decisions

1. **The Model I's EI data bus is direct, not inverted.** MAME XORs the 1771's registers with &FF, but the Level II
   ROM's own cold-start loader writes ordinary WD commands (restore &03, read sector &8C) and reads the sector
   bytes into &4200; inverting them breaks both. The ROM's controller test is reproduced by reading &FF with no
   disk, and the 1771's READY bit (NOT READY) with a disk present.
2. **The Model I's cold start boots from the disk itself.** The Level II ROM's reset path at &0690 reads sector 0
   to &4200 and jumps; there is no separate boot ROM to declare. The drive-select latch powers up on drive 0.
3. **The FD1771 is a variant of the shared WD1772** (`set_1771`): FM only, 1770 step rates, no side select, and the
   2797's head-load/READY wiring because the EI's latch, not the chip, runs the motors.
4. **The Model III's /WAIT is modelled** (F4 bit 6): the boot ROM writes it after every byte and reads two bytes per
   status poll, so without it the second `INI` duplicates a byte.
5. **The .cas signal is one tape block** (the raw byte stream in MAME's encoding); the loader's acceleration moves
   the tape through its edge waits and fixed delays while the bits are still sampled from the signal.
6. **The `/CMD` parser follows the loader's own rule** (any record but 01/02 is a comment), not MAME's stricter
   table. A block's length of 0 or 1 is 256 or 257 (2 is 258), as TRSDOS counts it, and a transfer address may have a length of
   0, as 47 of the files do. Of the 5,383 different files here 4,207 read before that, and 5,331 since.
7. **No bezel**: the TRS-80's monitor is part of the machine and the project has no TRS-80 bezel model; the picture
   is drawn white on black, the correct aspect.
8. **The cassette input latch holds through the detector's pulse.** The Level II ROM's `CLOAD"name"` parses the name
   and sets up the load after its A5 sync, so the first D3 header bit's pulse arrives just before the ROM resets the
   input latch at &024C. A short OUTSIG* reset does not clear a latch whose set input is still active (the
   handbook's Z24 SR latch, Figure 12); the core keeps it set for the CASSOUT pulse's two equal phases, measured in
   tape T-states so accelerated loading keeps the same hold.
