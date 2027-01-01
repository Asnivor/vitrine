# The Nuova Elettronica Z80NE core

**Status (2026-12-29):** the five models work with the real firmware: the panel, both video cards, the keyboard, the
cassette interface and the floppy controller. NE-DOS 1.5, NE-DOS G.1 with its graphics BASIC, the 5.5K floppy BASIC
and SONE (CP/M) start from their disks. What is open is at the end.

## The models

Nuova Elettronica published the Z80NE in its magazine from issue 68 (October 1979): a Z80 in a kit, card by card on
a proprietary bus, which readers assembled to the configuration they wanted. The core offers five of those (the
`model` sync setting):

| Model | Cards | Video | Memory |
|---|---|---|---|
| `z80ne` | LX382 CPU, LX383/384 hex keypad and eight digits, LX385 cassette | none: the picture is the panel | 1K on the CPU card (32K modelled, as MAME maps it) |
| `z80net` | the above, and LX388 video with LX387 keyboard | MC6847, 32 x 16 characters, 512 bytes at EC00 | 64K modelled |
| `z80netb` | the above, and the LX548 16K BASIC (EP548) at 0000-3FFF | the LX388's | 48K above the ROM |
| `z80netf` (default) | the above, and the LX390 floppy controller (FD1771) with 56K | the LX388's | 56K at 0000-DFFF; boot EPROM at F000-F3FF or 8000-83FF |
| `z80neg` | the later machine: LX529 graphics video card with LX390 floppy | SY6545, 80 or 40 by 24 characters, attributes, 40/80 mode | 56K at 0000-DFFF |

`boot_rom` (Z80NETF only) chooses what starts the machine: EP382 hex monitor, EP548 16K BASIC, EP390 5.5K floppy BASIC
boot loader, EP1390 NE-DOS 1.5 boot loader (the default), or EP2390 NE-DOS G.1 boot loader. `graphics_boot_rom`
(Z80NEG only) chooses between EP2390 (the default) and EP683, which starts SONE. Two presets go with them: "Z80NETF with
the 5.5K floppy BASIC" and "Z80NEG with SONE".

## Hardware as emulated

### The processor and the clock

A Zilog Z80 at 1.92 MHz (`kCpuHz`), one T-state per `ExecuteOne()`. The core's clock is the processor's cycle count.
The machine's timers run from the same count: the LX383's 1 kHz scan (every 1920 cycles), the LX385's 38.4 kHz tape
sampler (every 50 cycles) and its UART's 16x clock (100, 200 or 400 cycles). The frames of the models with the LX388
are 32041 cycles (the MC6847's 262 lines of 912 ticks of a 14.31818 MHz crystal, accumulated in integer arithmetic);
the first model runs at 50 Hz (38400 cycles).

### The LX383 and LX384: hexadecimal keypad and eight digits

Ports F0-F7 write the eight digits' segments (active low; F0 is the rightmost), F8-FF start the single-step one-shot
that pulses the NMI. A 74LS93 counter runs at 1 kHz: its low three bits address the display RAM and open one digit's
cathode, its four bits pick one of the sixteen keys that port F0 reads back in bits 0-3, with CTRL in bit 4, the key's
contact in bit 7 (active low). The key state is resampled every sixteen counter steps, as the board's buffers settle.
The panel's picture draws the digits as bright as the share of the time each is lit (the shared `LightMeter`), lit in
red seven-segment shapes, with the 4 x 4 keypad laid out as on the LX384 (7 8 9 A / 4 5 6 B / 1 2 3 C / 0 F E D), the
RST and CTRL keys beside it. The first model's picture is that panel; its on-screen keys are drawn in the picture and
clickable. `flat_screen("z80ne")` is true.

### The LX388 video card

A Motorola MC6847 (shared `devices/video/mc6847` through `cores/shared/vdg_screen.h`) on a 14.31818 MHz crystal
(the article's 3.58 MHz at the chip; the NTSC frame of the shared device), with 512 bytes of video RAM at EC00-EDFF
showing 32 x 16 characters. Each byte's bits 0-5 are the character; bits 6-7 select the mode exactly as the card's
Table 2: `00` and `10` alphanumerics, `11` inverse alphanumerics, `01` semigraphics 6 (pins INV, A/S and INT/EXT
as MAME's callback wires them). Port EB bit 7 reads the field sync, high during vertical blanking (the monitor's
and BASIC's waits for it loop while it is high). The card's colours are the shared device's default MC6847 palette
(green text on dark green, black border); the real machine went to a television through the modulator or a
monochrome monitor, which is noted as unverified.

### The LX387 alphanumeric keyboard

A KR2376 encoder (shared `devices/io/kr2376`) with a code table of its own, taken from z80ne.com's table of the keyboard,
and the keys in the Italian keyboard's rows (the article's photograph): `\` 1-0 ' ^ BS, LINE FEED, QWERTYUIOP
`[` `]` RETURN, SHIFT LOCK, ASDFGHJKL `@` `+`, Shift `<` ZXCVBNM `,` `.` `-` Shift, Ctrl BREAK SPACE BREAK Ctrl. Port EA
reads the code (bits 0-6) and the strobe (bit 7, high while a key is held). SHIFT and SHIFT LOCK (a latching key) and
CTRL are the encoder's shift and control inputs; the BREAK keys pulse the NMI. The on-screen keyboard follows those
Italian rows, with its own cream, dark-key and red-BREAK look. Which contact each key is on isn't known and can't be seen
by a program: the core gives each its own.

### The LX385 cassette interface

An AY-3-1015 / CDP1854 UART at ports EE (data) and EF (status on a read: bit 0 overrun, 1 framing error, 2 parity
error, 3 transmit buffer empty, 4 data available, 5 end of character, 6 and 7 one; control on a write: bits 1-0 00
reset the UART and 01 pulse RDAV, bit 2 the transmit clock enable, bits 3 and 4 /TAPEA and /TAPEB low to run a
recorder). The frame is eight data bits, even parity (the `parity_check` setting; the P4 jumper), one stop bit. The
interface's sampler at 38.4 kHz measures the length of each tone cycle: shorter than 7200/baud samples is a 1, longer
a 0, and a gap leaves a 1. On the tape a 1 bit is eight cycles of 2400 x baud/300 Hz and a 0 bit four of half that
(1200 baud: 9600 and 4800 Hz): the local WAVs are at those tones. Writing to the tape: the UART's serial output
picks the half period of a square wave at the same rate. Two recorders' slots exist (`tape`, `tape2`); the tape deck
is the shared `cores/shared/cassette` with its transport buttons and CSW write-back. The monitor's motor writes run
the deck only while Play is down. `accelerate_loaders` (on)
runs the tape and the UART on to the next byte while a program waits for it: the program and the memory are the same.

### The LX390 floppy controller

A Western Digital FD1771 (FM, single density) at ports D0-D3 and D7 (command/status D0, track D1, sector D2, data D3
and D7), built on the shared WD1772 in its FD1771 mode (`set_1771`), with the drive latch at D6: bits 0-3 choose up
to four 5.25-inch drives, bit 5 the side.
Reading port D6 releases the boot EPROM's shadow over 0000-03FF (the ENH line). The bus is not inverted: MAME's
driver complements every data byte to and from the controller, which the ROMs' plain FD1771 commands (0x07, 0x17,
0x88, 0xA8, 0x1A) contradict; the listings and EP1390/EP2390 were followed instead. Disks are IMD, DMK, JV1/JV3
(loaders shared with the TRS-80 formats, the FD1771 directory mark) and the flux images; four slots `disk1` to
`disk4`; a written disk comes back in IMD (or as a captured flux image). Drive sounds and lights use the shared
`DriveActivity`, `DiskInfo` and `DriveLight` services. A command that loads the head starts
the motors of all the drives, which share a line, and they run on for 4 seconds after the last operation, as Nuova
Elettronica's article on the board (number 75) says. Their spin-up is 1 ms: the board's 75 ms wait for the head, and
the 250 ms that the article gives for a Tandon to reach its speed, aren't there.

NE-DOS (EP1390/EP2390) is TRS-80 compatible single density: 40 tracks, 10 sectors of 256 bytes numbered 0-9, the
directory on track 17; SONE uses 10 sectors numbered 1-10 with the directory on track 3. z80ne.com's NE-DOS IMD
files have their directory track's data marks converted (to ordinary ones) so PCs could write them; the DMK files
keep them. SONE's disk is protected: track 1 has an eleventh sector, number 30, whose length code of 1 means 16 bytes to a
Read Sector command without the `b` flag (the FD1771's other lengths). SONE reads it before its first prompt and wipes the memory if
the length is wrong.

### The LX529 graphics video card (model `z80neg`)

From the circuit diagram and the description in Nuova Elettronica 86/87. A Synertek SY6545-1 (shared
`devices/video/crtc6845`, type `Sy6545`) on a 14 MHz crystal: a 1.75 MHz character clock, and with the ROM's registers 112
characters of 8 dots a line and 27 rows of 12 lines a frame.

- **Memory.** Four 2K RAMs side by side make one memory of 29-bit words: RAM 0 is the character, RAMs 1 and 2 are for
  graphics, and five bits of RAM 3 are the attributes. The processor can't address them. An access to the SY6545's register
  31 (port 8D) has the word at the update address (registers 18 and 19) moved in the next blanking, and steps the address;
  the status register's bit 7 is 0 until then. An output to port 80 makes the next move a write, an input from it a read. A
  write stores what the ports 80, 84, 88 (port A of the three PIOs) and the latch at 8E hold; a read brings the word to the
  same ports. The latch keeps its value, so an attribute stays in force until another is written.
- **Attributes**, each on when its bit is 0: 0 blink (1.5 Hz), 1 reverse, 2 underline (on the character's eleventh line,
  left out where a descender is), 3 double brightness, 4 graphics.
- **Graphics.** A character with bit 4 at 0 is 4 by 6 points of 2 by 2 dots, from RAMs 0, 1 and 2, half a byte for each
  line of points, the lowest bit on the left. A full screen has 320 by 144 points, and text and graphics mix freely.
- **Characters.** EP529 (00-7F) and EP530 (80-FF), 8 by 12 dots in 16 bytes each.
- **40 columns.** Bit 1 of PIO 2's port B halves the character clock, so that dots are twice as wide.
- **The rest.** PIO 1's port B (85) is the LX387 keyboard, inverted, bit 7 low while a key is held. PIO 0's port B (81) is
  the printer, whose busy line is bit 0 of PIO 2's port B: each write is a character, and what is printed goes to a file. Any access to port 8F starts the LX530 beeper: two 555s, for
  110 ms of 986 Hz by their resistors and capacitors.

The picture is 720 by 312 dots, what a monitor shows of the frame, in the 4:3 of its tube.

### Memory maps

- `z80ne`, `z80net`: 64K RAM modelled; the EP382 ROM at 8000-83FF and a copy of its first kilobyte at 0000-03FF at
  reset until the first read of 8000-83FF (MAME's model; the expansion's ENH only raises the 0000-03FF shadow there).
  On `z80net`, EC00-EDFF is the LX388's video RAM.
- `z80netb`: EP548's 16K at 0000-3FFF, RAM 4000-FFFF with the video RAM at EC00.
- `z80netf`: 56K RAM 0000-DFFF; EC00-EDFF the LX388's video RAM; the boot EPROM at F000-F3FF (EP390/EP1390/EP2390)
  or EP382 at 8000-83FF; EP548 as the 16K ROM. The boot EPROM's first kilobyte shows at 0000-03FF until a read of
  8000-F3FF or of port D6 releases it (the ENH line).
- `z80neg`: 56K RAM 0000-DFFF; the boot EPROM at F000 (EP2390 1K, EP683 2K) with its first 1K shadowed at 0000-03FF.

## Controls

- The hex keypad: "Hex 0" to "Hex F" and "Hex CTRL" (the controller's "Keypad" group); on the first model bound to the
  PC's digits and letters A-F and Right Alt; on the models with the LX387 to the PC's numeric keypad.
- The LX387 keyboard: "Key A" and the like, "Shift" (Left/Right Shift), "Ctrl", "Key Shift Lock" (Caps Lock, a
  latching key), "Key Return", "Key Backspace", "Key Line Feed" (Tab), "Key Space", "Break" (End).
- Tape: Play Tape, Stop Tape, Rewind Tape, Next Tape Block, Prev Tape Block, Record Tape (the shared cassette's).
- Reset and Power.

## Settings

- `model`: the five models above (default `z80netf`).
- `boot_rom` (Z80NETF): EP382, EP548, EP390, EP1390 (default), EP2390.
- `graphics_boot_rom` (Z80NEG): EP2390 (default), EP683.
- `baud` (cassette): 300, 600 or 1200 (default 1200).
- `parity_check` (the LX385's P4 jumper): default on.

## Media

Slots: `tape` and `tape2` (WAV, CSW), and on the models with the LX390 `disk1` to `disk4` (IMD, DMK, DSK and the
flux images HFE, MFM, SCP, RAW, HXCSTREAM, IPF, CTR). Loading scripts in `src/host/typing/loading.cpp`: a tape is the
EP382 monitor's load (CTRL-6, A, Play, then a key, 1000 and CTRL-4 to run it); a disk is Space at the NE-DOS
message, Ctrl and `[` (Escape) for the graphics monitor, or `B` in the EP390 monitor; EP683 starts SONE's disk by
itself.

A disk image picks its own model on the start screen and with `run --game` (`src/host/shelf/recognise.cpp`): NE-DOS 1.5
begins with `31 FC 41 21 DC 42`, NE-DOS G.1 with `31 FC 41 CD DA 42`, SONE with a jump and "IPL". The 5.5K BASIC's disk has
17 sectors of 128 bytes on its first track.

## Firmware

See `docs/firmware.md`. Files (SHA-1 in that table): `ep382.ic5`, `ep390.ic6`, `ep1390.ic6`, `ep2390.ic6`, `ep683.bin` (SONE; z80ne.com's `eprom 683`), the eight
EP548 chips `548-1.ic1` to `548-8.ic8`, `ep529.bin` and `ep530.bin` (or their version 2 patches). Non-inverted dumps
are wanted; `*_cpl` files are complemented and are not accepted.

## References and licences

- MAME's `src/mame/ne/z80ne.cpp` at 71e51f028ddc (BSD-3-Clause, Roberto Lavarone):
  read as a reference for the port map and preliminary model; its LX390 bus inversion was not followed.
- z80ne.com's hardware pages, floppy format research and software pages; the magazine's articles (Nuova Elettronica
  70, 72, 73, 84-85, 86-87, 89) as images; the ROM listings (EP382, EP390, EP1390, EP2390, EP683 SONE, the EP548
  BASIC); the SY6545-1 data sheet. Facts only; nothing was copied from them.
- Shared devices used as they are: `devices/cpu/z80`, `devices/video/mc6847`, `devices/video/crtc6845`,
  `devices/io/z80pio`, `devices/io/kr2376`, `devices/storage/floppy/controllers/wd1772` (FD1771 mode) and the
  TRS-80/IMD disk formats and flux tools, `cores/shared/{cassette,flux_station,machine_base,matrix_keyboard,slot_bay,
  vdg_screen,z80_debug}`.

## Tests

- `src/cores/z80ne/tests/`: the panel; the 16K BASIC answering a typed line; NE-DOS 1.5 and SONE from their disks (local);
  a tape loaded, and one recorded and loaded back; states while a tape and a disk run.
- `tests/roms/z80ne/`: five cases, one for each model, with our own ROMs, disk and tape. The LX529's has every
  attribute, graphics, words read back, the keyboard and both widths.
- `devices/storage/floppy/tests/wd1771_tests.cpp` has the sectors of 16-byte groups, and the TRS-80 formats' tests the DMK
  whose doubled bytes begin at an odd offset, both of which SONE's disk needs.

## Media tried

### Tapes

At 1200 baud on Z80NET: the 5.5K BASIC (`tapebas`, two tapes, the second read by the first), then each program. The BASIC
has Italian and English keywords, starts in Italian, and gives `COSA?` ("what?") for a word of the other language; a tape
runs only in its own.

- In English (`ENG`, `CLOAD`, `RUN`): bioritmb, buconero, cannibal, conto, delleran, disegni, flipper, legge373, lungheza,
  mastermi, missione, misto, nim, odissea, pronosti, randomiz.
- In Italian (`CARICA`, `ESEGUI`): calcolo, codabue, dadotrat, estrazio, gestione, numlotto, omingial, partita, quadrati.

- In machine code: bioritmi, three tapes of a kilobyte each, loaded one after the other with CTRL-6 and run from 0100. It
  draws its curves and asks for a date. The monitor reads CTRL as the key's contact opens, so CTRL is let go last.

### Disks

| Images | Model | What appeared |
|---|---|---|
| `disk01`, `disk02`, `disk12`, `disk21`, `disk27`, `disk28`, both `nedos/basic21+dos15` DMKs | Z80NETF | NE-DOS 1.5 |
| `convflp.imd` | Z80NETF | its own program, "CONVERSIONE FLOPPY" |
| `basic55k/basic55k.imd` | Z80NETF with EP390 | its menu, then "BASIC V 1.0" |
| `convflpg.imd` | Z80NEG | the same in 80 columns |
| `disk26.imd`, `nedosg/basicg10+dosg1.dmk` | Z80NEG | NE-DOS G.1 and its BASIC; `SETCIRCLE` draws |
| `sone/sone_fd.dmk` | Z80NEG with EP683 | "40K N.E. New Disk System - vers FS rev 1.7", and `DIR` |

By their first sector, disks 03 to 09, 11, 13 to 20, 22, 23, 26 and 29 (those marked `m` too), `convflpg`, `editasmg`
and `Games_NEDOS` are for the graphics model. Those two games disks hold no system: they go into the second drive.

## Open items

In the issue tracker, under [`core: z80ne`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+z80ne%22).

## Decisions

- The bus to the FD1771 is not inverted: the ROMs write plain commands. MAME inverts it.
- The LX388's timing is the article's, 14.31818 MHz, not MAME's 4.433619 MHz.
- MAME's bank at 8000-83FF that points into the RAM at 4000 is taken as a slip.
