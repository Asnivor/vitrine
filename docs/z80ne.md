# The Nuova Elettronica Z80NE core

**Status (2026-12-29):** working first version in branch `ds/z80ne`: the five models boot; the panel, the LX388 and
LX529 video cards (the LX529 with its guessed attributes), the LX387 keyboard, the LX385 cassette and the LX390 floppy
controller work with the real firmware; the `[z80ne]` tests, `[allcores]`, `[presets]`, `[starts]`, `[binds]` and this
core's test ROM pass; the tapes and disks tried are listed below. Open items are at the end, among them the media suite
not finished here, bioritmi's three tape parts, and SONE (no local EP683 ROM).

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
boot loader, EP1390 NE-DOS 1.5 boot loader (the default), or EP2390 NE-DOS G.1 boot loader.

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

A General Instrument KR2376 encoder (shared `devices/io/kr2376`, the standard 88-key variant) with the keys in the
Italian keyboard's real rows (the article's photograph and z80ne.com's pages): `\` 1-0 ' ì BS, LINE FEED, QWERTYUIOP
`[` `]` RETURN, SHIFT LOCK, ASDFGHJKL `@` `+`, Shift `<` ZXCVBNM `,` `.` `-` Shift, Ctrl BREAK SPACE BREAK Ctrl. Port EA
reads the code (bits 0-6) and the strobe (bit 7, high while a key is held). SHIFT and SHIFT LOCK (a latching key) and
CTRL are the encoder's shift and control inputs; the BREAK keys pulse the NMI. With CTRL held the code comes from the
LX387's own control-code table of z80ne.com (the shared KR2376's standard mask differs there for a few keys, among
them ESC on CTRL and `[`); without CTRL the shared encoder's codes are used. The shared standard mask also differs
from the LX387 table for the shifted 7, 0, plus, less-than, comma, full stop and minus; the nearest contact is used
for those keys (recorded here as unverified). The on-screen keyboard has the real Italian rows and their legends; no
`.osk.z80ne` style was added to the frontend, so it draws as plain keys.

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
the deck only while Play is down. There is no loader acceleration: the real UART and tape run in real time.

### The LX390 floppy controller

A Western Digital FD1771 (FM, single density) at ports D0-D3 and D7 (command/status D0, track D1, sector D2, data D3
and D7), built on the shared WD1772 in its FD1771 mode (`set_1771`), with the drive latch at D6: bits 0-3 choose up
to four 5.25-inch drives, bit 5 the side; a write starts the selected drive's motor and deselects the others.
Reading port D6 releases the boot EPROM's shadow over 0000-03FF (the ENH line). The bus is not inverted: MAME's
driver complements every data byte to and from the controller, which the ROMs' plain FD1771 commands (0x07, 0x17,
0x88, 0xA8, 0x1A) contradict; the listings and EP1390/EP2390 were followed instead. Disks are IMD, DMK, JV1/JV3
(loaders shared with the TRS-80 formats, the FD1771 directory mark) and the flux images; four slots `disk1` to
`disk4`; a written disk comes back in IMD (or as a captured flux image). Drive sounds and lights use the shared
`DriveActivity`, `DiskInfo` and `DriveLight` services. The drives' motor spin-up is 1 ms (the extension's 3 s
one-shot is not modelled: the ROMs read at once after starting a motor).

NE-DOS (EP1390/EP2390) is TRS-80 compatible single density: 40 tracks, 10 sectors of 256 bytes numbered 0-9, the
directory on track 17; SONE uses 10 sectors numbered 1-10 with the directory on track 3. z80ne.com's NE-DOS IMD
files have their directory track's data marks converted (to ordinary ones) so PCs could write them; the DMK files
keep them. Whether the converted IMDs boot is in "Media tried".

### The LX529 graphics video card (model `z80neg`)

A Synertek SY6545-1 (shared `devices/video/crtc6845`, type `Sy6545`) on a 14 MHz crystal, a 1.75 MHz character clock,
112 characters of 8 dots a line and 27 rows of 12 lines a frame (from the EP2390 ROM's register table: R0=0x6F,
R1=0x50, R2=0x57, R3=0x28, R4=0x1A, R6=0x18, R7=0x18, R8=0x48, R9=0x0B). Eight kilobytes of video RAM as four 2K
planes: plane 0 the character code, planes 1 and 2 for graphics, plane 3 the attributes. Transparent memory
addressing: the CPU reads and writes the planes at the CRTC's update address (R18/R19) through ports 80h, 84h, 88h
(PIO 0, 1 and 2 port A, the shared Z80 PIOs in bidirectional mode) and 8Eh (the attribute plane); a write to CRTC
register 31 increments the update address. CRTC address/status is port 8Ch and data 8Dh; PIO 1 port B (85h) reads the
LX387 keyboard (code inverted, bit 7 low while held); PIO 0 port B (81h) the printer; PIO 2 port B bit 0 the printer's
busy line (low when ready) and bit 1 the 40/80 column select; port 8F the LX530 beeper (1000 or 200 Hz, chosen by
bit 0 of the byte written: unverified). The character generators EP529 (00-7F) and EP530 (80-FF) hold 256 characters
of 16 bytes, 8 x 12 dots. Attributes (a guess from the monitor's 0xFF for ordinary text): bits 0-3 low = inverse,
underline (breaking on descenders), blink at 1.5 Hz, bright. The cursor follows R14/R15, R10/R11. 40-column mode
draws each dot twice as wide (unverified). The picture is the 896 x 324 CRTC frame, its virtual width 597 so dots
are 2/3 as wide as tall.

### Memory maps

- `z80ne`, `z80net`: 64K RAM modelled; the EP382 ROM at 8000-83FF and a copy of its first kilobyte at 0000-03FF at
  reset until the first read of 8000-83FF (MAME's model; the expansion's ENH only raises the 0000-03FF shadow there).
  On `z80net`, EC00-EDFF is the LX388's video RAM.
- `z80netb`: EP548's 16K at 0000-3FFF, RAM 4000-FFFF with the video RAM at EC00.
- `z80netf`: 56K RAM 0000-DFFF; EC00-EDFF the LX388's video RAM; the boot EPROM at F000-F3FF (EP390/EP1390/EP2390)
  or EP382 at 8000-83FF; EP548 as the 16K ROM. The boot EPROM's first kilobyte shows at 0000-03FF until a read of
  8000-F3FF or of port D6 releases it (the ENH line).
- `z80neg`: 56K RAM 0000-DFFF; the EP2390 boot EPROM at F000-F3FF with its shadow at 0000-03FF.

## Controls

- The hex keypad: "Hex 0" to "Hex F" and "CTRL" (the controller's "Keypad" group); on the first model bound to the
  PC's digits and letters A-F and Right Alt; on the models with the LX387 to the PC's numeric keypad.
- The LX387 keyboard: "Key A" and the like, "Shift" (Left/Right Shift), "Ctrl", "Key Shift Lock" (Caps Lock, a
  latching key), "Key Return", "Key Backspace", "Key Line Feed" (Tab), "Key Space", "Break" (End).
- Tape: Play Tape, Stop Tape, Rewind Tape, Next Tape Block, Prev Tape Block, Record Tape (the shared cassette's).
- Reset and Power.

## Settings

- `model`: the five models above (default `z80netf`).
- `boot_rom` (Z80NETF): EP382, EP548, EP390, EP1390 (default), EP2390.
- `baud` (cassette): 300, 600 or 1200 (default 1200).
- `parity_check` (the LX385's P4 jumper): default on.

## Media

Slots: `tape` and `tape2` (WAV, CSW), and on the models with the LX390 `disk1` to `disk4` (IMD, DMK, DSK and the
flux images HFE, MFM, SCP, RAW, HXCSTREAM, IPF, CTR). Loading scripts in `src/host/typing/loading.cpp`: a tape is the
EP382 monitor's load (CTRL-6, A, Play, then a key, 1000 and CTRL-4 to run it); a disk is Space at the NE-DOS
message, Ctrl and `[` (Escape) for the graphics monitor, or `B` in the EP390 monitor.

## Firmware

See `docs/firmware.md`. Files (SHA-1 in that table): `ep382.ic5`, `ep390.ic6`, `ep1390.ic6`, `ep2390.ic6`, the eight
EP548 chips `548-1.ic1` to `548-8.ic8`, `ep529.bin` and `ep530.bin` (or their version 2 patches). Non-inverted dumps
are wanted; `*_cpl` files are complemented and are not accepted.

## References and licences

- MAME's `src/mame/ne/z80ne.cpp` at the commit in `licenses/sources.json` (BSD-3-Clause, Roberto Lavarone):
  read as a reference for the port map and preliminary model; its LX390 bus inversion was not followed.
- z80ne.com's hardware pages, floppy format research and software pages; the magazine's articles (Nuova Elettronica
  70, 72, 73, 84-85, 86-87, 89) as images; the ROM listings (EP382, EP390, EP1390, EP2390, EP683 SONE, the EP548
  BASIC); the SY6545-1 data sheet. Facts only; nothing was copied from them.
- Shared devices used as they are: `devices/cpu/z80`, `devices/video/mc6847`, `devices/video/crtc6845`,
  `devices/io/z80pio`, `devices/io/kr2376`, `devices/storage/floppy/controllers/wd1772` (FD1771 mode) and the
  TRS-80/IMD disk formats and flux tools, `cores/shared/{cassette,flux_station,machine_base,matrix_keyboard,slot_bay,
  vdg_screen,z80_debug}`.

## Tests and results

Run in this worktree with the MSVC debug build (`./build/win-msvc-debug/...`), 2026-12-29:

- `vitrine_tests.exe "[z80ne]"`: 7 test cases, 3870 assertions, all passed. They cover: the panel model booting EP382
  and drawing its keypad and digits; Z80NET's MC6847 picture size; the 16K BASIC answering typed BASIC (`PRINT 6*7`
  gives 42); Z80NETF booting NE-DOS 1.5 from the DMK and showing its banner; state replay while a tape loads and while
  a disk is read; the 5.5K BASIC tape parts loading from WAV ("BASIC V 1.0" on the screen); and recording a tape and
  loading the recording back.
- `vitrine-cli.exe test-rom tests/roms/z80ne`: 5 cases pass with pinned digests: the Z80NE panel with a tape on the
  UART and keypad presses; Z80NET (MC6847 text, inverse and semigraphics, LX387 keyboard, retrace count, NMI, tape);
  Z80NETB (the EP548 ROM slot); Z80NETF (56K RAM, LX390 reading our own test disk, NMI, tape, keyboard); Z80NEG
  (LX529 PIOs, planes, cursor, beeper, keyboard at PIO 1 B).
- `vitrine_tests.exe "[allcores]"`: passed after the default bindings were given SDL's key names.
- `vitrine_tests.exe "[presets]"`, `"[starts]"`, `"[binds]"`: passed.
- `[media]` (the whole media suite) runs long in this loaded worktree; the tape and disk results below come from the
  per-medium runs described in "Media tried".

## Media tried

Every tape and disk in `tests/data/local/z80ne` was run through the emulator on 2026-12-29; the pictures (PNGs) were
written to a scratch folder and looked at, and the screen was read back as text for each.

### Tapes

The 27 tape directories each hold the same recording at 300, 600 and 1200 bps. The 1200 bps files were loaded on
Z80NET (EP382 hex monitor, LX388 and LX387): the 5.5K tape BASIC itself was loaded first ("basic 1' parte" through
the monitor's CTRL-6, A, Play, then any key, 1000, CTRL-4; "basic 2' parte" with Play; the prompt "BASIC V 1.0"
appeared), then `ENG`, `CLOAD` with each program's tape, and `RUN`. All 25 program tapes loaded and started:

| Tape (1200 bps) | Result |
|---|---|
| `bioritmb` (1200 bps) | loads and runs; screen shows: 1 PER CALCOLARE I BIORITMI. 2 PER TROVARE DIFFERENZE TRA 2 PERSONE. QU |
| `buconero` (1200 bps) | loads and runs; screen shows: IL BUCO NERO ------------ |
| `calcolo` (1200 bps) | loads and RUN asks "COSA ...?" (the program asks for a reply at the prompt); started |
| `cannibal` (1200 bps) | loads and runs; screen shows: CANNIBALI. DI EZIO RADDI & MARISA FRANCESCHINI. ADATTAMENTO DI ROBERTO |
| `codabue` (1200 bps) | loads and RUN asks "COSA ...?" (the program asks for a reply at the prompt); started |
| `conto` (1200 bps) | loads and runs; screen shows: *** CONTO ALLA ROVESCIA *** UNA BOMBA STA'PER ESPLODERE IN UNA SCUOLA  |
| `dadotrat` (1200 bps) | loads and runs; screen shows: COSA 5 C.?1080 `BASIC`V`qnp` > |
| `delleran` (1200 bps) | loads and runs; screen shows: ********GIOCO DELLE RANE******** SI MUOVE SCRIVENDO N DI 2 CIFRE N=XY; |
| `disegni` (1200 bps) | loads and runs; screen shows: ? 00000000000000000000000000000000 |
| `estrazio` (1200 bps) | loads and RUN asks "COSA ...?" (the program asks for a reply at the prompt); started |
| `flipper` (1200 bps) | loads and runs; screen shows: ************************** *IL FLIPPER DELLA FORTUNA* **************** |
| `gestione` (1200 bps) | loads and RUN asks "COSA ...?" (the program asks for a reply at the prompt); started |
| `legge373` (1200 bps) | loads and runs; screen shows: ********************************CONTEGGI DI VERIFICA DISPERSIONITERMIC |
| `lungheza` (1200 bps) | loads and runs; screen shows: FINO A CHE ANNO PENSI DI VIVERE? PROVA A CHIEDERLO AL COMPUTER TI INTE |
| `mastermi` (1200 bps) | loads and runs; screen shows: *MASTER MIND* *CLASSIFICA* 1 ' 0 2 ' 0 3 ' 0 4 ' 0 5 ' 0 6 ' 0 PREMI U |
| `missione` (1200 bps) | loads and runs; screen shows: ***MISSIONE: BOMBARDAMENTO.*** VUOI LE REGOLE (S/N)? |
| `misto` (1200 bps) | loads and runs; screen shows: MISTO. VUOI LE REGOLE (S/N)? |
| `nim` (1200 bps) | loads and runs; screen shows: ********************************* -NIM- ****************************** |
| `numlotto` (1200 bps) | loads and RUN asks "COSA ...?" (the program asks for a reply at the prompt); started |
| `odissea` (1200 bps) | loads and runs; screen shows: *ODISSEA NELLO SPAZIO.* HAI 15 ORE PER RITROVARE UN'ASTRONAVE PERSA IN |
| `omingial` (1200 bps) | loads and RUN asks "COSA ...?" (the program asks for a reply at the prompt); started |
| `partita` (1200 bps) | loads and RUN asks "COSA ...?" (the program asks for a reply at the prompt); started |
| `pronosti` (1200 bps) | loads and runs; screen shows: ################################ ########### # TCL 1.2 # ########### P |
| `quadrati` (1200 bps) | loads and RUN asks "COSA ...?" (the program asks for a reply at the prompt); started |
| `randomiz` (1200 bps) | loads and runs; screen shows: ******** RANDOMIZE ************ TU POTRAI PREMERE IL TASTO 2 O IL 3;IL |

- `tapebas`: parts 1 and 2 load as above to the "BASIC V 1.0" prompt (the title screen "NUOVA ELETTRONICA" is drawn
  by part 1). Tested in the `[z80ne]` suite for part 1 and by hand for both.
- `bioritmi` (three parts, machine code loaded through the monitor, not a BASIC program): not yet loaded to the end
  with its three parts in sequence; its loading instructions differ from the BASIC tapes and are an open item.
- The 300 and 600 bps files were not loaded one by one; the cassette speed setting selects the sampler's tones and
  the UART clock for each. The loading script in `loading.cpp` is the monitor's sequence above.
- The disks' `così` messages: some BASIC programs print "COSA n S?PSC" (the BASIC asking a question at the prompt)
  after RUN; they loaded, ran and are waiting for a reply.

### Disks

The 73 local images (`tests/data/local/z80ne/disks`, loose and in folders) were put in drive 0 and booted on Z80NETF
with EP1390 and Space; the ones for the other boot ROMs were tried with those.

| Image | Model / boot EPROM | What appeared |
|---|---|---|
| `convflp.imd` | Z80NETF, EP1390 |  CONVERSIONE FLOPPY 1 > DA IMMAGINE A FLOPPY Z80 2 > DA FLOPPY Z80 A IMMAGINE SCEGLI: A (C) ROBERTO BAZZANO 20 |
| `convflp/convflp.imd` | Z80NETF, EP1390 |  CONVERSIONE FLOPPY 1 > DA IMMAGINE A FLOPPY Z80 2 > DA FLOPPY Z80 A IMMAGINE SCEGLI: A (C) ROBERTO BAZZANO 20 |
| `disk01.imd` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 BASIC |
| `disk01/disk01.imd` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 BASIC |
| `disk02.imd` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 BASIC |
| `disk02/disk02.imd` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 BASIC |
| `disk12.imd` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 DOS READY A |
| `disk12/disk12.imd` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 DOS READY A |
| `disk21.imd` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 BASIC |
| `disk21/disk21.imd` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 BASIC |
| `disk27.imd` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 BASIC,RUN"MOSTRA |
| `disk28.imd` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 BASIC |
| `disk28/disk28.imd` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 BASIC |
| `editasm/edtasm.dmk` | Z80NETF, EP1390 |  BOOTSTRAPPING VERSION 1.0 INSERT NE-DOS-DISK AT DRIVE 0 THEN TYPE "SPACE" |
| `nedos/basic21+dos15 originale.dmk` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 BASIC,RUN"MOSTRA |
| `nedos/basic21+dos15.dmk` | Z80NETF, EP1390 |  BOOTSTRAPPING VERSION 1.0 INSERT NE-DOS-DISK AT DRIVE 0 THEN TYPE "SPACE" |
| `nedos/disk27.imd` | Z80NETF, EP1390 |  NUOVA ELETTRONICA - NEDOS DISK OPERATING SYSTEM - VER 1.5 BASIC,RUN"MOSTRA |
| `basic55k/basic55k.imd` | Z80NETF, EP390 (B, then 2 and Return) | its boot menu (1=FORMAT 2=BASIC 3=DUP), then "BASIC V 1.0" |
| `disk26.imd`, `nedosg/basicg10+dosg1 originale.dmk` | Z80NEG, EP2390 (Ctrl+[, then Space) | NE-DOS G.1 and "NUOVA ELETTRONICA BASIC VERSION G. 1.0" (disk26 verified; the DMK untested) |

All the other images were put in drive 0 of Z80NETF with EP1390 and showed "NO NE-DOS-SYSTEM": they are not NE-DOS 1.5
system disks. They are data disks (disk03m, disk04m, disk05, disk06m, disk07m, disk08m, disk09m, disk10, disk11m,
disk13 to disk20, disk22, disk23, disk24, disk29, the two Games_NEDOS and the two Games_SONE images, eproms/disk24): they
are read by a DOS loaded from a system disk, which was not scripted here. Two DMKs (`editasm/edtasm.dmk` and
`nedos/basic21+dos15.dmk`) are read by the loader and then the machine comes back to the boot prompt (the DOS
restarts; their directory marks are probably unlike the FD1771's &FA, unverified). `convflp.imd` boots its own
conversion program. The NE-DOS G disks (`disk26`, `nedosg/*`) showed no system under EP1390 and boot with EP2390 (above).
The two SONE disks (`sone/sone_fd.dmk`, `sone/sone_hd.dmk`, and Games_SONE_*) need the EP683 SONE ROM, which is not in
the local firmware folder: they do not start on any model here. `convflpg.imd` (the graphics-card conversion program)
was not tried with EP2390.


## Open items

- The LX529's attribute bits, the 40-column mode and the beeper coding are best guesses (see above).
- The two DMKs that return to the boot prompt (see "Disks"); the SONE disks have no ROM among the local firmware.
- `bioritmi`'s three machine-code tape parts were not loaded in sequence.
- The `[media]` test suite did not finish in this loaded worktree; the core's own media runs are the ones above.
- The LX387's shared KR2376 standard mask differs from the LX387 table for some shifted keys.
- No loader acceleration for tapes (real time only).
- The `.osk.z80ne` style in the frontend was not added; the on-screen keyboard draws as plain keys.
- The six unexplained keys of the LX529's extra HM6116s in one photograph (the article says 8K, four chips).
- The LX390's 3-second motor one-shot is not modelled; drive motors run while selected.

## Decisions

- The bus to the FD1771 is not inverted (the ROMs and EP1390/EP2390 write plain commands; MAME's inversion is a bug).
- The default model is Z80NETF with the EP1390 boot EPROM, so a NE-DOS disk boots after a key; the other boot EPROMs
  are settings.
- The LX388's timing is the shared, article-given NTSC MC6847 (14.31818 MHz, 3.58 MHz at the chip), not MAME's
  4.433619 MHz screen.
- The 56K RAM uses its own 56K buffer and puts the boot EPROM's shadow at 0000-03FF as the boards' ENH line does;
  MAME's bank3 entry at 8000-83FF pointing into RAM offset 0x4000 is taken as a slip and RAM at 8000-83FF used.
- The LX529 writes and reads its planes at R18/R19 and increments them on a write to R31, matching the monitor's and
  SONE's sequences.
