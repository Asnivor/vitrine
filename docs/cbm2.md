<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Commodore CBM-II (B128, B256, CBM 610/620/710/720, P500)

## Status

The CBM-II core boots Commodore BASIC 4.0 to `READY.` on every model: B128, B256, CBM 610, CBM 620,
B128-80HP, CBM 710, CBM 720, P500 (NTSC) and P500 (PAL). The prompt answers a typed `PRINT 6*7` with
` 42` on every model, typed either through the controller's named keys or through `default_bindings()`.
The 80-column machines render their 6845 text screen (including the high-profile 14-line character rows),
the P500 renders its VIC-II 40-column colour screen, and the 6581 SID produces audio (verified with a
register-written tone and by per-frame length). The IEEE-488 device-8 drive serves D64/D80/D82 images:
`DIRECTORY` lists them (paginating with `MORE` as BASIC 4.0 does), and a program loads over `LOAD"..."`,8
and runs (`VIEW BAM` on the local `cbm2_flop` image, and the P500 lists `p500_flop`). Savestates replay
deterministically and round-trip, including a mounted drive.

Not yet done: the expansion port and cartridges, the 6551 ACIA's serial
lines and interrupts, and some accuracy items listed under **Open items**.

## Machines

| Model id | Machine | CPU | RAM | Video | Video standard | TOD clock |
|---|---|---:|---:|---|---|---:|
| `B128` (default) | B128 (low-profile) | 6509 at 2 MHz | 128 KiB | MC6845 80x25, 9x8 cells | NTSC-style TPI strap, CRTC 127x262 = 60.1 Hz | 60 Hz |
| `B256` | B256 | 6509 at 2 MHz | 256 KiB | MC6845 80x25, 9x8 cells | NTSC-style, CRTC 127x262 = 60.1 Hz | 60 Hz |
| `CBM610` | CBM 610 | 6509 at 2 MHz | 128 KiB | MC6845 80x25, 9x8 cells | PAL-style, CRTC 128x313 = 49.9 Hz | 50 Hz |
| `CBM620` | CBM 620 | 6509 at 2 MHz | 256 KiB | MC6845 80x25, 9x8 cells | PAL-style, CRTC 128x313 = 49.9 Hz | 50 Hz |
| `B128HP` | B128-80HP | 6509 at 2 MHz | 128 KiB | MC6845 80x25, 9x14 cells | high-profile, CRTC 109x367 = 50.0 Hz | 60 Hz |
| `CBM710` | CBM 710 | 6509 at 2 MHz | 128 KiB | MC6845 80x25, 9x14 cells | high-profile, CRTC 109x367 = 50.0 Hz | 50 Hz |
| `CBM720` | CBM 720 | 6509 at 2 MHz | 256 KiB | MC6845 80x25, 9x14 cells | high-profile, CRTC 109x367 = 50.0 Hz | 50 Hz |
| `P500` | P500 (NTSC) | 6509 at 1,022,727 Hz | 128 KiB | VIC-II 6567R8, 40 columns | NTSC, 65x263 | 60 Hz |
| `P500P` | P500 (PAL) | 6509 at 985,248 Hz | 128 KiB | VIC-II 6569R3, 40 columns | PAL, 63x312 | 50 Hz |

The ROM tables select the CRTC geometry: the low-profile boards choose 127x262 (NTSC strap) or 128x313
(TPI2 PC bit 6 clear); the high-profile boards choose the 109-char, 14-scanline, 367-line table.

## Hardware as emulated

### 6509 and memory

The MOS 6509 is the 6502 family variant `M6502Variant::Nmos6509` in `devices/cpu/m6502`. Its two bank
registers are at logical `$0000` (bank `i`, the execution bank) and `$0001` (bank `y`): every fetch and
operand access uses bank `i`; reads of `$0000`/`$0001` return the registers and writes write the old bank
and then change the register. The `(zp),Y` opcodes `$B1` (LDA) and `$91` (STA) use bank `y` for the final
data access (including the page-cross dummy read), as MAME's `m6509.cpp` and its opcode list specify.
Both registers reset to `$0F` (the system bank). The link supplies 20-bit physical addresses
(`read20`/`write20`).

The board maps, as MAME's `cbm2.cpp`:

- **B series, DRAM on (view 0):** physical banks 1-4 are the 128/256 KiB main RAM (bank 1 = the first
  64 KiB); bank 15 is the system bank:
  - `$0000-$07FF` buffer RAM, `$0800-$0FFF` extended buffer RAM;
  - `$8000-$BFFF` BASIC (16 KiB), `$D000-$D7FF` video RAM (2 KiB), `$E000-$FFFF` KERNAL (8 KiB);
  - `$D800-$D8FF` MC6845 (even: status/index, odd: data/register), `$DA00-$DAFF` SID (`$20` mirrored),
    `$DB00-$DBFF` external CIA (not fitted, reads `$FF`), `$DC00-$DCFF` 6526 CIA, `$DD00-$DDFF` 6551
    ACIA, `$DE00-$DEFF` 6525 TPI1, `$DF00-$DFFF` 6525 TPI2.
  - DRAM off (TPI1 PB4 clear) selects view 1: system memory mirrored in every bank.
- **P500:** bank 0 is RAM at `$00000-$0FFFF`; `$10000-$3FFFF` is RAM where DRAM is on and the fitted RAM
  covers it; `$F0000-$F07FF` buffer RAM, `$F8000-$FBFFF` BASIC, `$FC000-$FCFFF` character ROM,
  `$FD000-$FD3FF` video RAM (1 KiB), `$FD400-$FD7FF` colour RAM (1 KiB, low nibble), `$FD800-$FD8FF`
  VIC-II registers, `$FDA00-$FDAFF` SID, `$FDC00-$FDCFF` CIA, `$FDD00-$FDDDF` ACIA,
  `$FDE00-$FDEFF` TPI1, `$FDF00-$FDFFF` TPI2, `$FE000-$FFFFF` KERNAL.

### 6525 TPI (`devices/io/mos6525`)

`Tpi6525` is ported from MAME's `6525tpi.cpp`: the three ports and DDRs, interrupt mode (port C edge
inputs enabled by DDRC bits, AIR priority and clearing), the CA/CB handshake outputs, and the IRQ line.
TPI1 reads the IEEE-488 bus on PA and PB, drives the bus on its outputs, receives the 2x-mains TOD
toggle on PC0 and the CIA IRQ on PC2; its CA/CB outputs select the 80-column character set
(`graphics`) or, on the P500, `statvid` and `vicdotsel`. TPI2 scans the keyboard: PA and PB drive the 16
row lines, PC bits 0-5 read the columns; PC bits 6/7 carry the NTSC strap on the low-profile boards and
`VICBNKSEL` on the P500, and TPI2 PC bit 7=1 distinguishes the high-profile boards.

### CIA, SID, ACIA, interrupts and time

The 6526 CIA (`devices/io/cia6526`, Mos6526 model) is at `$DC00`. Its port A is the IEEE-488 DIO bus
(driving it when the TPI1 PA talk-enable bit is set, reading it when listening; joystick trigger lines 6/7
pull bits low); port B reads the two joysticks' four directions each. Its IRQ drives TPI1 PC2 (active low),
whose latch raises the CPU IRQ through TPI1; the P500 VIC-II IRQ is ORed with it. The 2 MHz/1 MHz system
clock steps the CIA every cycle.

The 6581 SID (`devices/sound/sid`, libresidfp) is at `$DA00` and clocked at the CPU clock, batched up to
each register access and to the frame end, resampled by the SID wrapper to 48 kHz mono (duplicated to both
channels). The 6551 ACIA (`devices/io/mos6551`) is at `$DD00`; registers and the transmit queue work, its
IRQ never asserts and there is no serial line model (TPI1 PC4 stays released).

The mains-derived TOD signal toggles TPI1 PC0 at 2x the model's 50/60 Hz rate, calling `Cia6526::tod_pulse()`
on each falling edge (so the CIA's own 10 Hz divider sees 50 or 60 Hz) and raising a TPI1 interrupt once
per mains cycle.

### IEEE-488 and the drive

The host drives the bus through TPI1 PA bits (DC, TE, REN, ATN, DAV, EOI, NDAC, NRFD) and the CIA port A
data byte; DIO direction follows TE. Each control line is taken as the TPI1 output pin when its DDR bit is
1 and released otherwise, wired-AND with the drive's level. The drive at the DOS level (`IeeeDrive`, adapted
from the PET core) speaks device 8's Commodore DOS: LISTEN/TALK, channel OPEN/CLOSE, the status channel 15,
the directory `$`, and PRG files; it handles the DAV/NRFD/NDAC/EOI handshake and writes saved programs back
into D64/D80/D82 images. A channel's read position is kept across repeated TALK commands for the same
channel (BASIC 4.0's `DIRECTORY` re-talks while reading the directory); UNLISTEN/OPEN/CLOSE reset it.
The D80/D82 geometry is the 8050/8250 one (77 or 154 tracks of 29/27/25/23 sectors, directory at 39/1).
The drive is never ROM-executed and only device 8 is emulated.

### 80-column video (B series)

`Crtc6845<Machine>` is Type 2 (Motorola MC6845) clocked once per 2 MHz CPU cycle, exactly as MAME clocks
its MC68B45. The register file is at `$D800/$D801`. Rendering is a clean raster: the 80x25 character
display is drawn character by character as the CRTC's display-enable is true, with the 9-pixel cell from
the 4 KiB character ROM (`(graphics << 11) | ((code & 0x7f) << 4) | ra`), reverse video from screen-code
bit 7 or MA13, the cursor inverted where CUDISP is active, and a black border around the 720x200 (LP) or
720x350 (HP) active area in a 768-pixel-wide buffer with a 4:3 virtual aspect. The `phosphor` setting picks
green, amber or white ink. The frame is exactly the ROM's CRTC table size (127x262, 128x313 or
109x367 character clocks), giving 60.1, 49.9 or 50.0 Hz refresh.

### P500 video

The shared `devices/video/vic2` chip runs as a 6567R8 (NTSC) or 6569R3 (PAL) at the CPU clock. A custom
video-read callback implements the P500's VIC memory map: in Phi2, `statvid` selects the 1 KiB dedicated
video RAM or the RAM bank selected by `VICBNKSEL`; in Phi1, `vicdotsel` selects the 4 KiB character ROM
or the same RAM bank. The CPU sees the VIC, colour RAM, character ROM and video RAM at `$FD...`. The
picture is the VIC's completed frame cropped to the C64 core's visible window (420x235 NTSC, 404x284 PAL),
decoded with `vic2_rgb_palette`. The CPU is held by RDY on badlines (BA low); a read during AEC returns the
bus data without side effects, and the low nibble of the CPU's last data is supplied as the VIC's colour
source on the first badline cycles.

### Keyboard

TPI2's PA/PB outputs drive the 16 keyboard matrix rows and PC bits 0-5 read the six columns; the matrix
is transcribed from MAME's `cbm2` input ports (its own layout: ESC, TAB, CTRL, SHIFT, C=, cursor keys,
F1-F10, the numeric keypad including `00`, `CE`, `?`, the Commodore symbols). Both SHIFT keys share PB0
bit 4, as on the board; `SHIFT LOCK` is a latched control that pulls the same line low. The controller
exposes each key as `Key <legend>`, two joysticks (`P1`/`P2` Up/Down/Left/Right/Fire), `Reset` and
`Power`. The on-screen keyboard (`cbm2` shape, `.osk.cbm2`) lays out the function row, typing block, cursor
keys and keypad with wide SHIFT, RETURN and SPACE keys.

## References and licences

- **MAME** (`github.com/mamedev/mame`), BSD-3-Clause: `src/mame/commodore/cbm2.cpp` (memory maps, ROM
  sets, TPI/CIA/VIC/CRTC wiring, keyboard matrix and key names, system reset), `src/devices/cpu/m6502/m6509.*`,
  `om6509.lst`/`dm6509.lst` (the bank registers and `$B1`/`$91`), and `src/devices/machine/6525tpi.*`
  (ported to `src/devices/io/mos6525/`). Notice: THIRD-PARTY-NOTICES; licence:
  `licenses/MAME-cbm2-BSD-3-Clause.txt`.
- **Shared devices:** the 6502 core (`devices/cpu/m6502`, floooh/chips zlib + Vitrine additions), the 6845
  (`devices/video/crtc6845`, CPCHawk GPL), the VIC-II (`devices/video/vic2`, VirtualC64 GPL and VICE
  palette), the SID (`devices/sound/sid`, libresidfp GPL-2.0+), the CIA (`devices/io/cia6526`, VirtualC64
  and VICE), the ACIA (`devices/io/mos6551`, XRoar GPL). Their READMEs record the details.
- **Firmware and test media:** local Commodore ROMs under `tests/data/local/firmware/cbm2/` and MAME
  software-list images under `tests/data/local/cbm2/mame-sl/`; never committed.

## Firmware

Declared requirements resolve by SHA-1 (`vitrine-cli firmware --core cbm2`). The local directory also has
other revisions and variants that the core does not use (r1 BASIC/KERNAL sets, the b500 set, Hungarian
CBM 620 ROMs, the BX256HP 8088 ROM, PLA dumps); only the files below are declared and loaded.

| Requirement id | Local file | Size | SHA-1 | MAME set / chip |
|---|---|---:|---|---|
| `cbm2.b128.basic_lo` | `b500_b128_901243-04a.u59` | 8192 | `08d333208060ee2ce84d4532028d94f71c016b96` | b128/b128hp 901243-04a (u59) |
| `cbm2.b128.basic_hi` | `b500_b128_901242-04a.u60` | 8192 | `7c6de17d46a3343dc597d9b9519cf63037b31908` | b128/b128hp 901242-04a (u60) |
| `cbm2.b256.basic_lo` | `b500_b256_901241-03.u59` | 8192 | `2d46be2cd89594b718cdd0a86d51b6f628343f42` | b256/b256hp 901241-03 (u59) |
| `cbm2.b256.basic_hi` | `b500_b256_901240-03.u60` | 8192 | `0d7f77746290afba8d0abeb87c9caab9a3ad89ce` | b256/b256hp 901240-03 (u60) |
| `cbm2.kernal` | `b500_b128_901244-04a.u61` | 8192 | `abb26418b9e1614a8f52bdeee0822d4a96071439` | B-series 901244-04a (u61) |
| `cbm2.char` | `b500_901237-01.u25` | 4096 | `e63bf18da48e5a53c99ef127c1ae721333d1d102` | low-profile 901237-01 (u25) |
| `cbm2.char_hp` | `b128hp_901232-01.u25` | 4096 | `e7f3cbc8e282f79a00c3e95d75c8d725ee3c6287` | high-profile 901232-01 (u25) |
| `cbm2.p500.basic_lo` | `p500_901236-02.u84` | 8192 | `f50240407bade901144f7e9f489fa9c607834eca` | p500 r2 901236-02 (u84) |
| `cbm2.p500.basic_hi` | `p500_901235-02.u83` | 8192 | `1b9a55f12f8cf025754d8029cc5324b474c35841` | p500 r2 901235-02 (u83) |
| `cbm2.p500.kernal` | `p500_901234-02.u82` | 8192 | `097197d4d08e0b82e0466a5f1fbd49a24f3d2523` | p500 r2 901234-02 (u82) |
| `cbm2.p500.char` | `p500_901225-01.u76` | 4096 | `adc7c31e18c7c7413d54802ef2f4193da14711aa` | p500 901225-01 (u76) |

The four B128 files are required by default; the other model sets are optional until that model is chosen.
The local ROM directory names carry a MAME-set prefix because the same SHA-1 appears in several sets.

## Controls and settings

Sync settings:

- `model`: `B128` (default), `B256`, `CBM610`, `CBM620`, `B128HP`, `CBM710`, `CBM720`, `P500`, `P500P`.
- Cosmetic setting `phosphor`: `Green` (default), `Amber`, `White` for the B-series raster.

Controls: all keyboard legends as `Key ...` (letters, digits, symbols, `Key F1`-`Key F10`, cursor keys,
`Key Return`, `Key Space`, `Key Left Shift`, `Key Right Shift`, `Key Shift Lock`, `Key C=`, `Key CLR/HOME`,
`Key INS/DEL`, `Key RUN/STOP`, `Key NORM/GRAPH`, `Key OFF/RVS`, the numeric keypad `Key KP ...`),
`P1/P2 Up/Down/Left/Right/Fire`, `Reset`, `Power`. `default_bindings()` maps a UK PC keyboard's positions
(leaving F1-F10 to the host hotkeys and the on-screen keyboard). The launcher card is by maker
**Commodore**; the 80-column machines use the CBM monitor bezel and the P500 the Commodore 1702 bezel.

## Media

| Slot | Formats | Operation |
|---|---|---|
| `drive_8` (IEEE-488 Drive 8) | D64, D80, D82 | Commodore DOS at device 8: `DIRECTORY` / `LOAD"$",8` for the directory, `LOAD"name",8` and `RUN`, `SAVE"name",8` (program files). D80/D82 use the 8050/8250 sector geometry. Drive activity is a 5.25" mechanism. |

The local MAME software-list zips (`cbm2_flop`, `p500_flop`) are the test media: the tests pick the `.d80`
entry, run `DIRECTORY` on B128 and P500, and load and run `VIEW BAM` from `1001test.zip`.

## Tests

- `src/cores/cbm2/tests/cbm2_tests.cpp` (`[cbm2]`): every model boots to BASIC and answers `PRINT 6*7`
  with ` 42` by controller buttons; the picture checks (non-empty inks, border, 4:3 virtual aspect);
  host-binding typing; determinism (`verify_determinism`) for B128, CBM 610, B128-80HP, P500 and P500P;
  audio sample length per frame for all models plus a SID tone; `DIRECTORY` listing and `LOAD`/`RUN` on
  `cbm2_flop`; `DIRECTORY` on `p500_flop`; state round-trip with a mounted drive.
- `src/devices/cpu/m6502/tests/m6509_tests.cpp` (`[m6509]`): bank register reset/read/write, banked
  execution and data, and `(zp),Y` bank-Y reads/writes with page crossing.
- `src/devices/io/mos6525/tests/mos6525_tests.cpp` (`[tpi6525]`): ports/DDR, interrupt-mode edges, AIR
  priority/clearing, port C event clearing and CA/CB manual outputs.

## Open items

- **Tape/datasette: not needed** (checked 2026-12-16). The board has a cassette port (TPI1 PB5/PB6/PB7 and the
  CIA's FLAG), but the kernal in both local ROM sets answers `SAVE "T",1` and `LOAD "T",1` with `?DEVICE NOT
  PRESENT` at once, on the B128 and the P500 alike, without asking for PLAY: it has no tape routines to drive the
  port. A datasette wired to the shared deck was built and tried on a branch (`cp/fl-cbm2`) and left unmerged, as
  no software here would use it.
- **Expansion port and cartridges:** the standard cartridge, 24K RAM, HRG and user-port cards are not
  emulated; the expansion bus and cartridges from the brief remain optional.
- **ACIA / RS-232:** only the register file and transmit queue are modelled; no IRQ, baud clock, receive
  or RS-232 port is attached.
- **6509:** the two banked opcodes follow MAME's cycle counts and bank-Y rule; the undocumented opcodes
  inherit the NMOS 6502 model. The 6502/6509's RDY behaviour is not exercised on the B series.
- **P500 VIC-II:** text mode boots, lists and loads; sprites, bitmaps, colour RAM fetching in the first
  three cycles after BA falls, badline timing and side-border effects need verification against real
  titles. The VIC's `VICBNKSEL` window is limited to the first 64 KiB as in MAME.
- **Keyboard/OSK layout:** the matrix and legends match MAME's input ports; the on-screen keyboard's
  physical row grouping of the function keys, cursor cluster and keypad should be checked against a
  photograph of the B128 keyboard (MAME's ports do not encode key positions).
- **Drive:** only device 8 and program files/directories/status are served; DOS commands (SCRATCH, RENAME,
  VALIDATE, FORMAT, COPY, sequential/relative files), multiple drives and the 8250's double-sided details
  are not implemented. D80/D82 write-back now has a local machine-command round-trip test: B128 saves
  a one-line program to a blank D80 or D82 and a fresh machine loads and runs it.
- **B-series video:** the output is a clean raster with a border; the analogue CRT/monitor profile, snow,
  exact HP/LP horizontal/vertical centring and the real green/amber tube characteristics are simplified.
- **ROM variants:** r1 BASIC/KERNAL revisions, the b500 set, German/Hungarian CBM 620 ROMs and the
  BX256HP/CBM 730 coprocessor boards are catalogued but not offered as models.

## Decisions

- The 6509 is a variant inside `M6502<Link>` (`Nmos6509`), with `read20`/`write20` on the Link for the
  20-bit bus, rather than a separate CPU class; the bank registers and `$B1`/`$91` special cycles follow
  MAME's `m6509.cpp`.
- The 6525 is a new shared device (`devices/io/mos6525`) ported from MAME with `std::function` callbacks
  and Vitrine savestates; the other cores are unaffected.
- The B-series frame length is fixed per model to the ROM's MC6845 register tables (127x262, 128x313,
  109x367 character clocks); the CRTC's own 6845 engine runs in lockstep and rendering is keyed to its
  logical column/row rather than a sequential raster, so the picture is stable regardless of the frame
  boundary phase.
- The P500 uses the existing C64 VIC-II device with an added optional video-read callback and Phi1/Phi2
  phase flag, keeping the C64's tests unaffected.
- The drive keeps its channel read position across repeated TALK commands; this is required by BASIC 4.0's
  `DIRECTORY` (observed on the bus: TALK channel 0, read two bytes, UNTALK, TALK channel 0 again).
- Directory BASIC lines are space-padded before the closing quote and ` PRG ` tag; a zero byte there split
  each entry into a phantom line numbered 18258 (the bytes of ` PRG `), so the padding is filled with
  spaces.
