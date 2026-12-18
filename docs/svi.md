# Spectravideo SVI-318 and SVI-328

Core id `svi`: Spectravideo's SVI-318 and SVI-328, the MSX's direct ancestors. Vitrine's own core, with one new
shared piece: the **SVI CAS** tape format (`src/devices/storage/tape/formats/svi_cas`).

## 1. Status

Built in one session (2026-12-13). What works:
- **Models and firmware.** The SVI-318 (16K, the rubber keyboard) and the SVI-328 (64K, the full-travel keyboard with
  its keypad), each in a PAL (TMS9929A) or NTSC (TMS9918A) version. Each boots its local SV extended BASIC to its
  prompt, and BASIC answers a typed line (`PRINT 6*7` gives 42). The BIOS version is a setting (1.11 by default,
  1.1 or 1.0).
- **The machine.** The Z80 at 3.58 MHz with an M1 wait on every M1 cycle; the memory banks switched by the PSG's port
  B (the cartridge, bank 21, the RAM cards' banks 22/31/32, the two cartridge ROM banks); the VDP at ports &80/&81 and
  &84/&85; the PSG at &88/&8C/&90; the PPI at &94-&9A for the keyboard rows, the joystick triggers and the cassette's
  motor, data and input. A frame is the VDP's (342 x 262 or 342 x 313 dots).
- **Keyboard and joysticks.** The SVI's own matrix (rows 0-8; the SVI-328's keypad on rows 9-10), its legends on the
  on-screen keyboard (`.osk.svi`), PC bindings, two Atari-style joysticks.
- **Cassette.** The SVI CAS format (MAME's `svi_cas.cpp`'s waveform) and WAV/CSW through the shared deck, with the
  BIOS's poll loops accelerated (on by default; a 388-frame real-time CLOAD in 103) and Record.
- **Cartridges.** The 32K slot at &0000-&7FFF, `rom`/`bin`; the TOSEC cartridges run.
- **Sound.** The AY-3-8910 (or YM2149) through `StereoSynth`, and the key click (the PPI's port C bit 7).
- **RAM cards.** SV-803 (16K at &8000-&BFFF) and SV-807 (64K in the banks 31/22) as a setting.
- **Disk.** The SV-801: a WD1793 with one or two 5.25" drives at ports &30-&38 and MAME's SVI `.dsk` layout, plus
  ImageDisk `.imd` (2026-12-14). Real software boots: **Disk BASIC 1.0** (the `diskbas.zip` master disk: at power-on
  it loads from the SV-801, `files` lists its programs, `load "1:demo1"` and `run` draw DEMO1's picture, and
  `save "1:test"` writes a file that survives Reset and comes out through `MediaBay::written`); **CP/M 2.22**
  (`cpm222ss.zip`, single-sided: `dir` lists `A:`, `stat` runs, `save 1 test.com` writes TEST.COM, which a fresh
  boot from the written image lists) and **CP/M 2.24** (double-sided `cpm224ds.zip` and the `.imd`
  `cpm224dd.zip`). A test reads a sector, writes one and reads the image back. `zcpr3.zip` (ZCPR3 CP/M) stays on a
  black screen after its boot loader (open item).
- **Services.** Memory domains (RAM, System Bus, VRAM, BIOS, cartridge, VDP registers), disassembly, trace, exec and
  step hooks, port and RAM watchpoints, the tape panel, drive activity and disk info, the sound-chip log, savestates,
  and the determinism test.

Not done: the SV-806 80-column card (its ROMs are declared but the card is not built), the SV-802 printer, the SV-805
RS-232, the SV-601/602/603 expander boxes, and MFM/FM disk formatting through the WD1793 (see §10).

## 2. The machines

| Model | RAM | Keyboard | Video |
|---|---|---|---|
| SVI-318 (PAL) | 16K at &C000 (sold as 32K with the VDP's 16K) | rubber, with the built-in cursor joystick | TMS9929A, 50 Hz |
| SVI-318 (NTSC) | the same | the same | TMS9918A, 60 Hz |
| SVI-328 (PAL) | 64K (&8000-&FFFF and, with bank 21 on, &0000-&7FFF) | full-travel, with the numeric keypad | TMS9929A, 50 Hz |
| SVI-328 (NTSC) | the same | the same | TMS9918A, 60 Hz |

The SVI-328 was sold as "80K" counting the VDP's 16K of video RAM. The two keyboards differ only in the keypad rows
(9 and 10, which the SVI-318 does not have) and their legends; the layout is MAME's `svi318.cpp` matrix.

## 3. The hardware, as emulated

### Clocks and the frame

- The 10.738635 MHz crystal: **/3** for the CPU (3.579545 MHz), **/6** for the PSG (1.789 MHz), **/2** for the VDP's
  dots (5.369 MHz). CPU cycles and dots are in the same 3:2 ratio as the MSX's.
- **The M1 wait.** As on the MSX, the engine holds /WAIT one cycle on every M1 cycle (opcode and prefix fetches and
  the interrupt acknowledge), so a NOP takes 5 cycles.
- **Frames** are the VDP's: 342 x 262 dots at 60 Hz, 342 x 313 at 50 Hz.

### Memory and banking

The 32K BASIC ROM sits at &0000-&7FFF. The PSG's port B (register 15) is the bank register, active low:

| Bit | Line | Low enables |
|---|---|---|
| 0 | cartridge | the 32K cartridge at &0000-&7FFF |
| 1 | BK21 | the SVI-328's lower 32K of RAM at &0000-&7FFF, in place of the ROM |
| 2 | BK22 | an SV-807's upper 32K at &8000-&FFFF |
| 3 | BK31 | an SV-807's lower 32K at &0000-&7FFF |
| 4 | BK32 | the SV-807's other bank (not modelled separately: one card) |
| 5 | CAPS | the CAPS LOCK lamp |
| 6 | ROM 2 | the cartridge's &8000-&BFFF half |
| 7 | ROM 3 | its &C000-&FFFF half |

The internal RAM: the SVI-328's 64K at &8000-&FFFF (and bank 21 at &0000 when bit 1 is low); the SVI-318's 16K at
&C000-&FFFF. An SV-803 adds 16K at &8000-&BFFF. An SV-807 adds two 32K banks at &0000-&7FFF (BK31) and &8000-&FFFF
(BK22), both winning over the internal ROM and RAM, as the card pulls /ROMDIS and /RAMDIS.

**Cartridges.** A cartridge board holds /ROMDIS low, so with one in the slot the BASIC ROM is disabled and the
machine's power-on bank state (all lines low) runs the cartridge's &0000 (its `DI`/`LD SP` header). The emulator
boots a cartridge the same way: inserting one powers the machine on into it. The BIOS's own check of a cartridge
(the `F3 31` signature at &0000, ROM &7B26) is not used: a cartridge's board makes it unnecessary.

### Ports (the service manual's table)

| Port | Read | Write |
|---|---|---|
| &10, &11, &12 | printer status | printer data, strobe (SV-802, not modelled) |
| &30-&33 | WD1793 status, track, sector, data | WD1793 command, track, sector, data |
| &34 | bit 6 DRQ, bit 7 INTRQ | drive select and motor |
| &38 | | density and side |
| &50, &51, &58 | | SV-806's CRTC (not modelled) |
| &80/&81 | | VDP data / control (mirrored at &A0/&A1) |
| &84/&85 | VDP data / status (mirrored at &A4/&A5) | |
| &88 | | PSG register select |
| &8C | | PSG data (register 15: the bank register) |
| &90 | PSG data | |
| &94-&97 | | PPI port A/B/C/control (the control word at &97) |
| &98-&9A | PPI port A/B/C | |

The internal ports are mirrored in address bit 5 (MAME's `.mirror(0x22)`), so &A0/&A1, &A4/&A5 and the like
work too.

### The PPI, keyboard, joysticks and cassette

- **Port A (input):** bits 0-3 pulled high (the paddle input the SVI never used), bits 4-5 the two joysticks'
  triggers (low when pressed), bit 6 low when a cassette is in, bit 7 the cassette's input.
- **Port B (input):** the eight keys of the row the port C's low nibble selects (active low). Rows 9 and 10 are the
  SVI-328's keypad; the SVI-318 reads them released.
- **Port C (output):** bits 0-3 the row, bit 4 the cassette motor (low runs), bit 5 the cassette's data out, bit 7 the
  key click mixed into the sound.
- **The joysticks** are read on the PSG's port A: P1 up/down/left/right in bits 0-3, P2 in 4-7, active low; the
  triggers are on the PPI (above). The SVI-318's cursor keys are the same matrix keys as the SVI-328's.

### Interrupts

The VDP's /INT is the Z80's only interrupt (IM 1, &0038). The expander bus's /INT and the disk controller's INTRQ are
not wired to the CPU: the SV-801's routine polls its status, as the card's own software does.

### Video and sound

- The shared TMS9918 (see `src/devices/video/tms9918/README.md`) with its real access-slot timing: the visible area is
  the VDP's 284 x 294 at 50 Hz (51 border lines above and below) or 284 x 243 at 60 Hz (27 above, 24 below).
- The AY-3-8910 through `StereoSynth`; its port A reads the joysticks and its port B is the bank register. The YM2149
  is a setting. The key click is a one-bit level from the PPI's port C bit 7.

### The cassette

- **The signal.** The SVI's interface inverts the tape signal: the tape's high level reads as port A bit 7 low. Its
  FSK puts a bit's mark and space in one high/low pair (MAME's format): a "0" one 1200 Hz cycle, a "1" one 2400 Hz
  cycle, and each block behind a header of "0"/"1" pairs. The BIOS's reader times the bit from rising edge to rising
  edge, counting passes of its poll loop (`INC C : JR Z : IN A,(&98) : RLCA : JR cc`), about 48 CPU cycles a pass.
- **Loader acceleration** works on the BIOS's four poll loops, found by their bytes (`0C 28 xx DB 98 07 30/38 F8`):
  where the next edge is further off than three passes, the passes before it are made at once, stepping C and R and
  moving the tape on by their time. Every bit is still read from the signal. A real-time CLOAD of the TOSEC
  `Armoured Assault` takes 388 frames, accelerated 103, to the same loaded program.
- **CAS.** The MAME waveform's 44.1 kHz sample runs as pulse periods in 3.5 MHz T-states; each block's payload is
  kept in the `TapeBlock` (for a later flash loader). A block's first ten bytes of &D3 (or &D0) and its six-character
  name name the following data block on the tape panel. WAV and CSW play through the shared deck. Record writes CSW.

### Cartridges

The 32K slot: `rom` and `bin`, mapped whole at &0000-&7FFF when the PSG's bit 0 is low, and its two 16K halves at
&8000-&BFFF and &C000-&FFFF when bits 6/7 are low. Inserting or taking one out powers the machine on again.

### The SV-801 disk controller

A WD1793 with one or two 5.25" 40-track drives, its registers at ports &30-&38 (above). It has no ROM of its own:
the Disk BASIC master disk boots it through the SVI BIOS's disk boot (Disk BASIC 1.0 is on the disk, not in a
cartridge; CP/M's boot sector does the same). The image format is MAME's `svi_dsk`: 40 tracks, single-sided (172032
bytes) or double-sided (346112), track 0 side 0 with 18 sectors of 128 bytes and the rest 17 of 256. `.imd`
(ImageDisk) images of the same geometry are converted sector by sector on insertion. Vitrine still lays every track
down as MFM and the shared WD1793 decodes MFM regardless of the density bit, so a real SVI disk's FM track 0 (and
`cpm224dd.imd`'s mode-2 track 0) is read from the same MFM tracks: Disk BASIC, CP/M 2.22 and CP/M 2.24 (`.dsk` and
`.imd`) all boot, list and save. The density pin is latched by the SV-801 but not acted on; an FM implementation in
the shared WD1793 is the open item. The machine's Reset also resets the controller now.

## 4. References and their licences

| Source | Used for | Licence |
|---|---|---|
| The SVI-318/328 service and technical manual, the circuit diagrams, *The Magic of Spectravideo* and the SVI-328 manuals (local `docs/` of the SVI reference) | The memory map, the banks, the I/O port table, the PPI and cassette circuits, the character codes | Documentation |
| MAME `src/mame/spectravideo/svi318.cpp` and the `svi3x8` slot cards (`slot_sv801.cpp`) | The wiring and the models, ported | GPL-2.0-or-later, used under GPL-3.0-or-later (`LICENSE`) |
| MAME `src/lib/formats/svi_cas.cpp` (Sean Young), `svi_dsk.cpp` (Dirk Best) | The cassette waveform and the disk layout, ported | BSD-3-Clause (`licenses/MAME-svi-BSD-3-Clause.txt`) |
| The local SVI-902 *Disk BASIC User's Guide* (reference `docs/`), the SVI BIOS and the CP/M disks' own boot sectors | The boot flow (`load "1:..."`, `files`, `save`, `stat`, `save 1 ...`), the `.imd` layout | Documentation / the images' own code |
| The local BIOS dumps' own code (traced and disassembled) | The tape loops and their timings, the cartridge signature, the character codes | — |

## 5. Firmware

Local only, in `tests/data/local/firmware/svi/`; the core declares each with its SHA-1 and the firmware manager
resolves it. None is compiled into the binary.

| Id | File | SHA-1 | Size |
|---|---|---|---|
| `svi.bios111` (default) | `svi111.rom` (SV extended BASIC 1.11) | `10349ce675f6d6d47f0976e39cb7188eba858d89` | 32K |
| `svi.bios110` | `svi110.rom` (version 1.1) | `7d8daf52f78371ca2c9443e04827c8e1f98c8f2c` | 32K |
| `svi.bios100` | `svi100.rom` (version 1.0) | `07758272df475e5e06187aa3574241df1b14035b` | 32K |
| `svi.sv806` | `sv806.ic27` (the SV-806's character ROM, English) | `ed45cb0e9bd18a9d7bd74f87e620f016a7ae840f` | 4K |
| `svi.sv806se` | `sv806se.ic27` (Swedish) | `3f16d5513ad35692488ae7d864f660e76c6e8ed3` | 4K |

The BIOS setting: Automatic takes the newest present (1.11, then 1.1, then 1.0); a version name requires it.

## 6. Controls

- **Keyboard:** "Key 0".."Key 9", "Key A".."Key Z", "Key Minus", "Key Equals", "Key Backslash", "Key Left Bracket",
  "Key Right Bracket", "Key Colon", "Key Quote", "Key Comma", "Key Period", "Key Slash", "Key Shift", "Key Ctrl",
  "Key Graph", "Key Code", "Key Caps", "Key Esc", "Key Tab", "Key Stop", "Key Backspace", "Key Select", "Key Print",
  "Key Return", "Key Space", "Key Home" (CLS/HM), "Key Ins", "Key Del", "Key F1".."Key F5", the arrows, and the
  SVI-328's keypad ("Key Pad 0".."Key Pad 9", "+", "-", "*", "/", "Key Pad Enter", "Key Pad ,").
- **Joysticks:** "P1 Up/Down/Left/Right/B1", "P2 ...".
- **Tape:** Play, Stop, RTZ, Next/Prev Block, Record.
- **Power:** Reset, Power.

The PC bindings follow the keys' positions (Graph is Left Alt, Code Right Alt, Select End, Stop Page Down). F1-F5 are
left to the host's hotkeys and are on the on-screen keyboard.

## 7. Settings

- **Sync:** model, BIOS, RAM card, sound chip, auto tape, loader acceleration, disk drives.
- **Cosmetic:** palette, signal (clean or composite), the set drawn (TV or monitor), PSG and key-click volumes.

## 8. Media

| Slot | Extensions |
|---|---|
| Cartridge | rom, bin |
| Tape | cas, wav, csw |
| Drive A, Drive B (with the SV-801 fitted) | dsk, imd |

Tests that use the local firmware or media skip when they are absent and say "(local)" in their names.

## 9. Tests

`src/cores/svi/tests/svi_tests.cpp`, tag `[svi]` (11 cases):
- the frame rate follows the video chip;
- every model boots to SV extended BASIC (local);
- BASIC answers `PRINT 6*7` with 42 on the SVI-328, and the SVI-318's keyboard types too (`PRINT 6+7`, local);
- a run is deterministic and a savestate halfway replays it;
- a TOSEC cartridge runs (Flipper Slipper, local);
- a CAS tape loads in real time and accelerated to the same program (local);
- a local BASIC tape round-trip: `CSAVE"T"` / `CLOAD"T"` on the SVI-328 and SVI-318 without Disk BASIC;
- the SV-801 reads a sector, writes one and reads the image back (local);
- Disk BASIC 1.0 boots from its master disk, `files` lists it, `save "1:test"` writes back through
  `MediaBay::written` and survives Reset, and `load "1:demo1"`/`run` draw DEMO1's picture (local);
- CP/M 2.22 boots, `dir` lists `A:`, `stat` runs, `save 1 test.com` writes back and the written image boots with
  `TEST` in its directory (local);
- CP/M 2.24 boots from the double-sided `.dsk` and the `.imd` image and lists `A:` (local).

`src/devices/storage/tape/formats/svi_cas/tests/svi_cas_tests.cpp`, tag `[svi_cas]` (3 cases): the markers and block
names, the pulse train's bytes, and a foreign file refused.

Results (debug, 2026-12-13, before the disk software tests): `[svi]` 4561 assertions in 8 cases, all passed;
`[svi_cas]` 12 assertions in 3 cases, all passed; `[allcores]` and `[osk]` passed. The full CTest suite ran 1199 tests: 1198 passed; the one failure was the
on-screen keyboard's check, caused by the SVI's keypad rows writing one row past the layout vector (fixed; `[osk]` then
passes). The hidden tools `[.svidump]` (the name table's codes) and `[.sviroms]` (a survey of the local cartridges)
remain: all five local game cartridges draw their pictures after 900 frames (Flipper Slipper, Frantic Freddy, Sector
Alpha and Super Cross Force about 3600 pixels; Music Mentor about 49,000); the 2K "Swedish Character Set" ROM is not
a game and draws nothing.

## 10. Open items

- **The SV-806 80-column card.** Its two character ROMs are declared; the card (an MC6845, 2K of RAM at &F000 and the
  ports &50/&51/&58) is not built, and the frontend has no second screen for it.
- **Disk format details.** Real SVI disks have an FM (single-density) track 0 and MFM after it; Vitrine lays track 0
  down as MFM and the shared WD1793 decodes MFM only (ignoring the density bit), which is why real `.dsk` and `.imd`
  images boot: an FM reader/writer in the shared WD1793 is the remaining fidelity gap. Disk BASIC's `dskfmt`
  command now has a local format/save/load round-trip test. Sector reads/writes are covered. `zcpr3.zip` (ZCPR3
  CP/M) loads its boot code to &D500 but stays on a black screen; not yet diagnosed.
- **The other cards:** the SV-802 Centronics printer, the SV-805 RS-232, the SV-601/602/603 expander boxes.
- **Flash loading** of CAS blocks (the payload is parsed and kept, but the BIOS's byte reader is not answered from it).
- **The composite television** decoder is the MSX's, reused unchanged; its PAL subcarrier against this crystal was not
  checked against a photograph.
- **The SVI-318's built-in cursor joystick** is the cursor keys only; its paddle input (PPI port A bits 0-3) is not
  modelled.

## 11. Decisions

- **A cartridge boots the machine.** Its board pulls /ROMDIS low and the power-on bank state runs its &0000; the
  emulator powers into a cartridge rather than through the BIOS's second boot path, which no code in the local ROM
  versions reaches.
- **The cassette input is inverted** by the interface, as the BIOS's rising-edge timing only makes sense that way.
  This was found by tracing the BIOS's bit counter (cross-bit intervals of ~46 counts instead of 30/62).
- **The BIOS's character codes are read, not ASCII.** SV BASIC's screen codes are its own (digits &10-&19, upper-case
  A-O at &21-&2F, the prompt "Ok" at &2F &4B), so the tests compare name-table codes.
- **The tape motor is a level.** SV BASIC leaves the motor on between commands, so a stopped tape starts whenever the
  motor is on (not only on a transition) and stops when it goes off.
- **MFM tracks for the SV-801's images**, for want of FM in the shared WD1793; see §10.
- **`.imd` images are converted to the SVI sector layout on insertion** (2026-12-14): the ImageDisk records
  (track header, sector map, normal and compressed sectors) become a 172032/346112-byte `.dsk` in memory, written
  back as `.dsk`. The disk slot accepts `dsk` and `imd`.
- **The SV-801 still needs `disk_drives` turned on** (None by default): it is an optional expansion card, like the
  other SVI cards, and the brief's rule is off unless the machine shipped with it.
