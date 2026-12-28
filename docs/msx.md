# MSX

Core id `msx` supports MSX1, MSX2, MSX2+ and MSX turbo R. See section 12 for the MSX2 models, results and limitations,
and section 13 for the turbo R.

MSX1 overview. Vitrine's own core, with two new shared pieces: the **SCC** (`src/devices/sound/scc`) and
the **MSX CAS** tape format (`src/devices/storage/tape/formats/msx_cas`). The TZX reader also learned block &4B
(Kansas City Standard), which TSX files use.

## 1. Status

Built (2026-12-12):
- **Models and BIOS.** Three models, MSX1 Europe, USA and Japan, each on its own BIOS and MSX BASIC (local
  firmware), or on C-BIOS 0.29a, which is shipped and free.
  - Each boots to MSX BASIC's "Ok" (Japan's in SCREEN 1), and BASIC runs what is typed.
  - The video standard follows the BIOS's own byte at &002B. The keyboard's legends follow &002C.
- **CPU and video.**
  - The Z80A at 3.58 MHz with the MSX engine's wait state on every M1 cycle.
  - The TMS9918A (60 Hz) or TMS9929A (50 Hz) on the 21.477 MHz master clock, with its VRAM access slots. Frames are
    342 x 262 or 342 x 313 dots, 59.92 or 50.16 Hz.
- **Slots and PPI.**
  - Primary slots by the PPI's port A; an expanded slot (3) with its secondary register at &FFFF, read back
    complemented.
  - BIOS in 0, cartridges in 1 and 2, RAM (16K, 32K or 64K) at the top of 3, or of 3-2 when a disk drive is fitted.
  - The PPI's port C: the keyboard row, the cassette motor and output, the CAPS light, the key click (heard).
- **Sound.** The PSG (AY-3-8910, or YM2149 as a setting) at 1.79 MHz:
  - port A reads the joysticks (with the pin 6/7 outputs of register 15), the JIS bit and the cassette;
  - port B drives the joystick pins.
- **Keyboard and joysticks.** The keyboard (11 x 8, every key including the keypad) and two joysticks (two
  triggers each). The on-screen keyboard has international and JIS legends.
- **Cartridges** (two slots), their mapper guessed from the ROM or chosen as a setting:
  - plain ROMs up to 64K, placed where their header says;
  - Konami, Konami with SCC (the SCC heard), Konami Sound Cartridge (Snatcher or SD Snatcher), ASCII 8K and 16K;
  - ASCII 8K/16K with battery RAM (kept per game, in one file by the ROM's hash);
  - R-Type, Cross Blaim, Harry Fox;
  - Panasoft's FM-PAC (section 12);
  - a SHA-1 table for the ROMs the guess gets wrong.

  Putting a cartridge in or taking it out powers the machine on again.
- **Tapes:**
  - CAS, TSX (TZX block &4B), WAV, CSW and TZX, on a deck whose motor the PPI runs;
  - loader acceleration of the BIOS's two timing loops (on by default; a 37-second load in 14 seconds of frames);
  - flash loading of TAPION/TAPIN from a CAS's or TSX's blocks (off by default; the same load in 5 frames);
  - all three give the same bytes;
  - SAVE onto a blank tape (kept as a CSW).
- **Disks.** The Philips/Sony disk interface: a WD2793 at &7FF8-&7FFF in the disk ROM's slot (3-3), one or two 3.5"
  double-sided drives.
  - Images: raw .dsk (720K, 360K, 640K, 320K; 40-track 180K and 160K) and extended DSK.
  - Written disks are kept as .dsk.
  - Disk BASIC boots a disk's AUTOEXEC.BAS, and MSX-DOS boots its MSXDOS.SYS.
- **Printer and services.**
  - The printer port to a file.
  - The debug services (memory domains, among them the VDP's registers and status, registers, disassembly, trace,
    exec, step, port and RAM hooks), the cartridge panel's report, the drive activity and disk report, the AY chip
    log.

## 2. The machines

The MSX standard (ASCII and Microsoft, 1983) fixed the chips and their wiring, and the makers (Philips, Sony,
Panasonic/National, Yamaha, Toshiba, Sanyo, Canon, Spectravideo and others) built to it. An MSX1 differs from another
in:
- its BIOS (the character set, the keyboard layout, the date format, the interrupt rate: the bytes at &002B-&002C);
- its RAM (8K to 64K, in any slot);
- its slot layout;
- whether it has a disk drive.

The core's models are therefore regions, each with the BIOS dumps of that region's machines (§5):

| Model | Video | Keyboard | Default BIOS |
|---|---|---|---|
| MSX1 (Europe) | TMS9929A, 50 Hz | International/UK | Sony HB-75P |
| MSX1 (USA) | TMS9918A, 60 Hz | International | Yamaha CX5MU |
| MSX1 (Japan) | TMS9918A, 60 Hz | JIS (kana) | National CF-2700 |

**The video setting.** "Video standard" Automatic takes the BIOS's own byte. The European BIOS dumps say 50 Hz,
except a few machines sold with 60 Hz.

**C-BIOS.** C-BIOS (the BIOS setting, or Automatic when the model's own isn't found) has European, international and
Japanese builds. It starts cartridges and has no BASIC.

## 3. The hardware, as emulated

### Clocks and the frame

- **The master clock** is 21.477272 MHz (six times the NTSC colour subcarrier). The CPU runs at a sixth of it
  (3.579545 MHz), the VDP's dots at a quarter (5.369 MHz, 3 dots per 2 CPU cycles), and the PSG at half the CPU's
  rate.
- **Frames.** A frame is the VDP's: 342 x 262 dots (59736 CPU cycles) or 342 x 313 (71364).
- **The M1 wait.** The MSX engine holds /WAIT for one cycle on every M1 (opcode and prefix fetches, interrupt
  acknowledges), so a NOP takes 5 cycles. The core adds the cycle as the Z80 fetches.

### Ports

| Port | Read | Write |
|---|---|---|
| &90 | Printer status (bit 1 BUSY) | Printer strobe (bit 0, low) |
| &91 | | Printer data |
| &98/&99 | VDP data / status | VDP data / control |
| &A0/&A1 | | PSG register select / data |
| &A2 | PSG data | |
| &A8-&AB | PPI (A slots, B keyboard columns, C) | PPI (A slots, C: bits 0-3 row, 4 motor off, 5 cassette out, 6 CAPS light off, 7 click; &AB bit set/reset) |

### Slots

- **The primary slot register** is the PPI's port A, two bits per 16K page.
- **A secondary slot register** belongs to an expanded slot. It sits at &FFFF in that slot (selected for page 3),
  and reads back complemented.
- **The layout:**

  | Slot | Contents |
  |---|---|
  | 0 | The BIOS and BASIC (32K at &0000); C-BIOS's logo ROM at &8000 |
  | 1, 2 | The cartridges |
  | 3 | RAM, from the top. With a disk drive fitted, slot 3 is expanded as on Philips's machines (the NMS 8245/8250, whose disk ROM is the ideal one): 3-2 the RAM, 3-3 the disk ROM at &4000. Loaders written for them select the RAM with `POKE -1,&HAA` (every page on 3-2): with the RAM in 3-0 they crash, as they do on machines laid out that way |

### Interrupts

The VDP's /INT goes to the Z80's /INT (IM 1, &0038); nothing else interrupts. The bus floats (&FF) on an
acknowledge.

### Video, sound, keyboard

- **Video.** The shared TMS9918 device, as in the MTX core (see `src/devices/video/tms9918/README.md`).
- **The PSG.** The shared AY. Its port A reads:
  - bits 0-5: the joystick register 15 bit 6 picks (low when pressed; a trigger also reads low while its pin's
    output bit in register 15 is low);
  - bit 6: the JIS layout bit, 1 on the Japanese model;
  - bit 7: the cassette input.
- **The key click** is the PPI's port C bit 7 as a 1-bit level into the mix.
- **The keyboard's rows** are the standard's. Rows 9 and 10 are the keypad.

### The cassette

- **The signal.** FSK at 1200 baud: a 0 is one cycle of 1200 Hz, a 1 two of 2400 Hz.
- **The BIOS's routines.** TAPION (&00E1) times a header's cycles to set the bit windows (&FCA4/&FCA5). TAPIN (&00E4)
  reads a byte: start bit, 8 bits, stop bits, each counted by edges in a fixed window.
- **Loader acceleration** works on the BIOS's two loops, which the core finds by their bytes:
  - the edge timer (`INC C : JR Z : IN A,(&A2) : XOR E : JP P`, 41 cycles a pass);
  - the window (`IN A,(&A2) : XOR E : JP P ... DJNZ`, 62 a pass).

  Where the next edge is further off than three passes, the passes before it are made at once: C or B and R step
  as they would, and the tape moves on by their time. This happens only while the input still matches E's bit 7;
  if it already differs, the BIOS exits on the first pass.
- **Flash loading** answers TAPION by moving the deck to the next block with bytes. It answers TAPIN with that
  block's bytes, each returned with carry clear.

### Disks

The disk ROM's own code (Sony's HB-701FD, and Philips's NMS 8245) gives the interface's layout:

| Address | Contents |
|---|---|
| &7FF8-&7FFB | The WD2793's registers |
| &7FFC | Bit 0: the side |
| &7FFD | Bits 0-1 the drive (3 none), bit 7 the motor |
| &7FFF (read) | Bit 6 !INTRQ, bit 7 !DRQ |

The ROM polls; INTRQ goes nowhere else.

**Which disk ROM.** The HB-701FD's ROM, and the VG-8235's, treat their drive as single-sided (both machines have
360K drives): a 720K disk fails with "Disk I/O error". The NMS 8245's ROM reads double-sided disks, so it is the
ideal dump (§5).

**The date prompt.** Disk BASIC asks for the date at power-on when there's no clock chip (the MSX1's case). RETURN
takes the one it suggests.

## 4. References and their licences

| Source | Used for | Licence |
|---|---|---|
| MSX Technical Data Book (ASCII, 1984); the MSX Red Book | Ports, slots, the PPI, the PSG's ports, the cassette, the BIOS's entries | Documentation |
| The MSX Assembly Page (Grauw), the MSX Resource Center wiki | Mappers, the SCC's registers, the keyboard matrix | Documentation |
| The BIOS's and disk ROMs' own code (read in the emulator) | Tape loops, the disk interface's bits | — |
| BizHawk's MSXHawk (`libHawk/MSXHawk`) | Read for comparison, not ported | MIT |
| C-BIOS 0.29a | Shipped as firmware (`firmware/msx`) | BSD-2-Clause |

openMSX (GPL-2.0) and blueMSX (its own licence) were not used. The mapper guess counts `LD (nnnn),A` writes to the
registers' addresses, the community's usual method. The SHA-1 table (`cores/msx/known_roms.inc`) is Vitrine's own,
from running the TOSEC ROMs with each mapper.

## 5. Firmware

Shipped: C-BIOS (`firmware/msx`, see its README). Local only (`tests/data/local/firmware/msx`), from archive.org's
"MSX System Roms And Bios" collection:

| Id | Ideal | Also known |
|---|---|---|
| `msx.bios_eu` | Sony HB-75P (UK) | Philips VG-8020, VG-8000/8010, Sony HB-10P/101P/201P/501P, Toshiba HX-10, VG-8020/20, SVI-738, HB-75D (German), HB-75F and VG-8020F (French) |
| `msx.bios_us` | Yamaha CX5MU | Spectravideo SVI-728 |
| `msx.bios_jp` | National CF-2700 | Sony HB-10/HB-701, National CF-2000, Pioneer PX-V60 |
| `msx.disk` | Philips NMS 8245 | NMS 8250, Sony HB-F500P (double-sided); Sony HB-701FD and Philips VG-8235 (single-sided: 720K disks fail) |

## 6. Controls

- **Keyboard:** "Key 0".."Key 9", "Key A".."Key Z", "Key Minus", "Key Equals", "Key Backslash", "Key Left Bracket",
  "Key Right Bracket", "Key Semicolon", "Key Quote", "Key Backquote", "Key Comma", "Key Period", "Key Slash",
  "Key Dead", "Key Shift", "Key Ctrl", "Key Graph", "Key Caps", "Key Code" (KANA), "Key F1".."Key F5", "Key Esc",
  "Key Tab", "Key Stop", "Key BS", "Key Select", "Key Return", "Key Space", "Key Home", "Key Ins", "Key Del", the
  arrows, and the keypad ("Key Pad 0".."Key Pad 9", "Key Pad *", "+", "/", "-", ",", ".").
- **Joysticks:** "P1 Up/Down/Left/Right/B1/B2", "P2 ..." (BizHawk's MSXHawk's names).
- **Mouse** (2026-12-28, the setting `mouse`: port 1 or 2, in the joystick's place): "Mouse X", "Mouse Y", "Mouse Left",
  "Mouse Right". It is `devices/io/msx_mouse`. *EASE*, *Cheese 2*, *Pencil* and the FS-A1GT's MSX-View all follow it.
- **Tape:** Play, Stop, RTZ, Next/Prev Block, Record.
- **Power:** Reset, Power.

The PC keyboard binds by position. Graph is Left Alt, Code is Right Alt, Select is End, Stop is Page Down. F1-F5
are left to the host's hotkeys, and are on the on-screen keyboard.

## 7. Settings

- **Sync:** model, BIOS (Automatic/Original/C-BIOS), memory, video standard, sound chip, each cartridge slot's
  mapper, VDP access timing, auto tape, loader acceleration, flash loading, disk drives (None/1/2, default 1),
  printer, FM-PAC.
- **Cosmetic:** palette, signal (clean or composite), PSG, SCC, FM and click volumes.

## 8. Media

| Slot | Extensions |
|---|---|
| Cartridge slot 1, Cartridge slot 2 | rom, mx1, mx2, bin |
| Tape | cas, tsx, tzx, wav, csw |
| Drive A, Drive B (with drives fitted) | dsk |

## 9. Tests

`src/cores/msx/tests/msx_tests.cpp`, tag `[msx]`:
- C-BIOS starts on every model.
- The frame rates.
- Each model boots its BIOS to "Ok" (local).
- BASIC answers `PRINT 6*7`.
- Determinism and a savestate halfway.
- The mapper guess.
- A Konami SCC cartridge's banks and SCC.
- Konami Sound Cartridges bank 64K of RAM, switch between SCC and SCC+, and round-trip their state.
- ASCII16 with SRAM.
- A CAS tape loads in real time, accelerated and flash-loaded, to the same bytes (local).
- A disk boots its game (local).
- BASIC saves to disk (local).

`src/devices/sound/scc/tests` cover the SCC.

**Surveys** (hidden, local):
- **`[.msxroms]`** runs every TOSEC MSX1 game ROM (1202) on the European model. It keeps the most it drew between
  frames 240 and 1500, and whether BASIC came up instead.
  - Results: 1175 draw their game, 7 fall to BASIC, 20 stay blank. Most of those 27 are TOSEC's `[b]` bad dumps; the
    rest are listed in §10.
  - It runs disks too, with `VITRINE_MSX_SLOT=3`. On a random 80 of TOSEC's 1809 game disks, 3000 frames each: 70 run
    their game, 7 end at BASIC's prompt (a loader that needs RUN, or that finished), and 3 go back to the BIOS's
    banner (Hype, Demonia, Pacman 84).
  - `VITRINE_MSX_TYPE` types after the run (`/` for RETURN), `VITRINE_MSX_SCREEN` prints the VDP's registers and
    the screen's text, `VITRINE_MSX_MAPPER` forces a mapper (which is how the SHA-1 table was made).
- **`[.msxdis]`** disassembles a ROM file, for reading the BIOS and disk ROMs.
- **`[.msxcrash]`** runs a medium and stops when the CPU reaches &0000 (a crash into the reset vector), printing the
  last 3000 instructions. It found the `POKE -1,&HAA` loaders (§3, Slots).

**Lesson.** Konami's 16K games (Yie Ar Kung-Fu, Road Fighter) have a blank moment between their logo and their
title, and the European BIOS's 3.6-second banner moved it onto the survey's one sample. Hence the sampling.

## 10. Open items

Konami's 64K Sound Cartridges are selected in each cartridge-slot mapper setting:
**Konami Sound Cartridge (Snatcher)** for banks 0-7, or **Konami Sound Cartridge (SD Snatcher)** for banks 8-15.
The cartridge slot may hold no ROM file: select one of these mappers and insert an empty RAM cartridge for a disk
game such as Snatcher. The 64K plain RAM is not battery-backed and is cleared when the cartridge is loaded.
The mode register (&BFFE-&BFFF, as MAME's `msx_cart_konami_sound_device`) makes banks writable (bit 4 all of them,
bits 0 and 1 banks 0 and 1, bit 2 bank 2 only with bit 5) and selects SCC+ mode (bit 5): the SCC at &9800 while bank 2
holds &3F in SCC mode, the SCC+ at &B800 while bank 3 has bit 7 set in SCC+ mode. A bank number outside the
cartridge's range maps nothing.

- ~~A tape the MSX records loads back with a byte wrong~~ (fixed 2026-12-21: CSW files played 0.46% fast; backlog 34).
- **More mappers:** Game Master 2, Zemina's, Panasoft, the Konami
  synthesiser's DAC.
- **Cartridges still failing** (good dumps): Harry Fox MSX Special, Ski Command [a2] and Soukoban (no header), Scope
  On.
- **Disks that crash** back to the banner: Hype, Pacman 84 (of the sample).
- **Other disk interfaces:** National/Panasonic's at &7FB8, Spectravideo's SVI-738, Toshiba's. A DMK image format.
- **Loader acceleration's other loops:** the header search at &1B34 and the level waits that check STOP. Today's
  acceleration covers the two timing loops.
- **The printer port:** no character set translation.
- **More on-screen keyboard layouts:** per maker (the Spectravideo's joystick-shaped cursor keys, the Philips's
  separate cursor block).

## 11. Decisions

- **MSX1 regions.** MSX1 models select a region. An MSX1's differences are its BIOS and slot layout, and the
  firmware ids take each region's machines' dumps.
- **A disk drive by default.** Disk drives default to one (the disk ROM in 3-3, the RAM in 3-2), as most disk software expects.
  "None" gives the full 28815 bytes for tape software.
- **Cartridges power-cycle.** A cartridge change powers the machine on again: a cartridge changed with the power on
  would crash a real MSX.
- **Battery RAM file.** All games' battery RAM is kept in one SaveRam file keyed by ROM hash, since the host restores
  SaveRam only at start-up.

## 12. MSX2 and MSX2+

Select a machine with the `model` sync setting. All use the existing Z80, input matrix, two cartridge
slots and PSG. Primary slot 0 contains the BIOS, and 3 is expanded. The table lists secondary slots within 3.

| Model | Machine | Video | RAM | Sub-ROM | Drive |
|---|---|---|---|---|---|
| NMS8245 | Philips NMS 8245 | V9938 PAL | 2 | 0 | 3 WD2793 |
| HBF1XD | Sony HB-F1XD | V9938 NTSC | 3 | 0 | 0 WD2793 |
| FSA1 | Panasonic FS-A1 | V9938 NTSC | 0 | 1 | None |
| CBIOS2EU, CBIOS2JP | C-BIOS MSX2 | V9938 PAL, NTSC | 2 | 0 | None |
| FSA1WX | Panasonic FS-A1WX | V9958 NTSC | 0 | 1 | 2 TC8566AF |
| HBF1XV | Sony HB-F1XV | V9958 NTSC | 0 | 1 | 2 WD2793 |
| CBIOS2P | C-BIOS MSX2+ international | V9958 NTSC | 2 | 0 | None |

C-BIOS boots cartridges with the shipped files. For BASIC, select the manufacturer's model and install
its firmware through the firmware manager. Automatic falls back to C-BIOS when the main ROM is absent.
Use Original to require the selected machine. The FS-A1 combined ROM supplies BASIC and the sub-ROM.
The NMS 8245 combined ROM also supplies the disk ROM. The HB-F1XV and FS-A1WX have identical
16K sub-ROMs. Both load Kanji BASIC in 3-1 and read a two-level font through D8-DB.
Their F4 cold-start latch has opposite polarity.

### MSX-MUSIC and the FM-PAC

Since 28 December 2026 the MSX2+ machines have their YM2413 (ports &7C and &7D) and its ROM, FM BASIC with the music
BIOS (`msx.fmbasic`, the same 16K in both): in slot 0-2 on the FS-A1WX, in 3-3 on the HB-F1XV. C-BIOS's MSX2+ has its own
(`cbios_music.rom`, shipped) in 3-3. The HB-F1XV had been given the HB-F1XD's slots; it has its memory in 3-0, the sub-ROM
and Kanji BASIC in 3-1 and the disk in 3-2 (MAME's `msx2p.cpp`).

The FM-PAC is a cartridge: its 64K ROM can be put in either slot (it is recognised by its "PAC2OPLL"), or the `fm_pac`
setting keeps it in slot 2 while nothing else is there (`msx.fmpac`). From MAME's `bus/msx/cart/fmpac.cpp`:

| Address | What it does |
|---|---|
| &4000-&7FFF | One of the ROM's four 16K banks |
| &5FFE, &5FFF | &4D and &69 show the 8K of battery memory at &4000-&5FFF |
| &7FF4, &7FF5 | The YM2413's register and data |
| &7FF6 | Bit 0: the chip answers ports &7C and &7D too |
| &7FF7 | The ROM's bank |

A machine with both a built-in chip and an FM-PAC has one YM2413 here, which both write: programs look for the ROMs and play
on the one that they find first. 138 of TOSEC's Japanese MSX2 disk games carry the check for either. Of twelve tried, all
play on FM with the FM-PAC in and none without (*Aleste*, *Aleste 2*, *Fire Hawk*, *Lulba 2* and *Fray* among them).

### Memory and clock

`mapper_ram` selects 64K to 4 MB in 16K segments, default 128K even on machines originally shipped with
64K. FC-FF select a segment per CPU page. Unconnected bits read high. The memory domain exposes physical RAM.
The RP5C01 at B4/B5 starts at `rtc_start` (default `1990-01-01 00:00:00`, years 1980-2079).
Only emulated CPU time advances the calendar. Savestates include subsecond phase. The cartridge
save-RAM library reserves key zero for the two 13-nibble battery banks.

### Video

The shared V9938 uses 128K VRAM. Ports 98-9B provide data, control/status, palette and indirect register access.
R14 extends addresses, R15 selects S0-S9, R19 compares scanlines and R23 scrolls vertically. In addition to
the original tile modes it draws 80-column text, Graphic 3 and packed Graphic 4-7, line-coloured sprites,
interlaced fields and alternate pages. The V9958 adds YJK/YAE colour, horizontal scrolling, masking,
two-page display, extended command addressing and WAIT. The output retains both fields at 568 pixels wide.
MSX1 continues using the existing TMS device and its composite decoder.

The device draws at scanline boundaries. Timing of commands comes from MAME's BSD-3-Clause
`src/devices/video/v9938.cpp` tables. The implementation follows Yamaha's V9938 Technical Data Book,
V9958 manual sections 5-1 to 5-3 and the MSX2 Technical Handbook. The original MSX2 slot and ROM
reference is MAME's `msx2.cpp`. The MSX2+ layouts use the local named ROMs and their port accesses.

### Disks and tests

The WD controller appears at 7FF8 and its BFF8 mirror. Both Sony ROMs poll WD registers.
The Panasonic uses the shared uPD765 with the TC8566AF drive latch, terminal count, status and FIFO.
The MSX1 DSK formats and write-back apply. For DOS 2 insert the kernel cartridge before the disk.

- `[msx2]` covers all three shipped C-BIOS models and replay, mapper and battery I/O, and local media.
  All five original models answered a typed `PRINT 6*7` with 42. Local tests resolve the maker dumps
  under `tests/data/local/msx/systemroms` and read individual TOSEC zip files in `tests/data/local/msx2`.
- Driver Loader v1.00 reached the DOS 1 prompt on all four disk machines. MSX-DOS 2.20 reached its
  prompt on the Philips with the 64K ASCII kernel (bank selection at 6000).
- Aleste ROM on FS-A1 entered gameplay after Space. The DSK conversion reached its intro on NMS 8245.
  Twinkle Star from MSX2+ TOSEC reaches its title on HB-F1XV.
- `[v9938]` checks the display modes, transfers, logical operations, timing, fields, sprite attributes and
  V9958 features. `[rp5c01]` covers leap day and replay.

Final Windows debug verification passed 19 MSX tests, 9 V9938 tests, 11 TMS9918 tests and the all-cores
contract test. Full CTest had 1173 passes and one unrelated FFmpeg skip. See [the progress log](msx2-progress.md)
for commands, diagnosis and individual results.

### Open items

- Raster changes are line-granular. CPU VRAM wait lengths are estimates. Video standard is fixed at startup.
  Sprite collision timing, mixed modes and command edge cases need hardware comparison.
  Light pen, trackball, expansion VRAM and external video are absent.
- RTC alarm and 12-hour operation, and the bundled productivity suites remain open.
- Aleste's disk works on every model since 2026-12-27: the disk ROM showed at &8000 as well as at &4000, so the BIOS
  started it twice and it took twice the memory. At &8000 only the controller's registers show now.
- *007 - A View to a Kill* restarted in a loop: with one drive the disk ROM also keeps memory for a pretend second
  one, and the game's files load over it. On a real machine Ctrl is held at power-on to drop it, and Vitrine's own disk
  start does that since 2026-12-28 (400 frames: 250 is too short on every model). *Demonia* and *007* start with it, and so
  does a disk that asks for Ctrl on its screen.
- F-1 Spirit 3D Special's opening disk stalled on both MSX2+ models. Further TOSEC testing is needed.

### MSX2 firmware

Local systemroms dumps from Philips, Panasonic and Sony. C-BIOS 0.29a files ship under firmware/msx.

| ID | File | SHA-1 |
|---|---|---|
| msx.8245 | NMS8245SystemROM1.08.bin | cc57c1dcd7249ea9f8e2547244592e7d97308ed0 |
| msx.a1 | Panasonic_FS-A1_firmware.rom | 7bbe3f355d3129592268ae87f40ea7e3ced88f98 |
| msx.xd | hb-f1xd_basic-bios2.rom | 4ce41fcc1a603411ec4e99556409c442078f0ecf |
| msx.xdsub | hb-f1xd_msx2sub.rom | 0fbd45ef3dd7bb82d4c31f1947884f411f1ca344 |
| msx.xddisk | hb-f1xd_disk.rom | 12f2cc79b3d09723840bae774be48c0d721ec1c6 |
| msx.wx | fs-a1wx_basic-bios2p.rom | e90f80a61d94c617850c415e12ad70ac41e66bb7 |
| msx.plus_sub | fs-a1wx_msx2psub.rom | fe0254cbfc11405b79e7c86c7769bd6322b04995 |
| msx.wxdisk | fs-a1wx_disk.rom | bb59c849898d46a23fdbd0cc04ab35088e74a18d |
| msx.wxfont | fs-a1wx_kanjifont.rom | 5aff2d9b6efc723bc395b0f96f0adfa83cc54a49 |
| msx.wxkanji | fs-a1wx_kanjibasic.rom | 1ef3956f7f918873fb9b031339bba45d1e5e5878 |
| msx.xv | f1xvbios.rom | 174c9254f09d99361ff7607630248ff9d7d8d4d6 |
| msx.xvdisk | f1xvdisk.rom | 5a4e7dbbfb759109c7d2a3b38bda9c60bf6ffef5 |
| msx.xvfont | f1xvkfn.rom | 218d91eb6df2823c924d3774a9f455492a10aecb |
| msx.xvkanji | f1xvkdr.rom | dcc3a67732aa01c4f2ee8d1ad886444a4dbafe06 |
| msx.cb2eu | cbios_main_msx2_eu.rom | d6aad8b5f84fe1dcd3f9018b81aa0ff3e30e4886 |
| msx.cb2jp | cbios_main_msx2_jp.rom | 47cc280f0d8b0611fdb1069e6fd7b854cae93546 |
| msx.cbplus | cbios_main_msx2+.rom | eedb8e7fa7a3add746b76a87077b3af8c2fc07aa |
| msx.cbsub | cbios_sub.rom | 2fcb40413e7d373f0f2dbdc815ce18746ddf3684 |
| msx.cb2logo | cbios_logo_msx2.rom | d4e5b98ce23573669fb44447582d656e390791c0 |
| msx.cbpluslogo | cbios_logo_msx2+.rom | db2635ef7e3f8589518dca65f2e3b515edc5372d |

## 13. MSX turbo R

Panasonic's FS-A1ST (1990) and FS-A1GT (1991), models `FSA1ST` and `FSA1GT`. Their code is in `msx.cpp` and `turbor.cpp`,
the processor in `src/devices/cpu/r800`, the FM chip in `src/devices/sound/ym2413`.

- **Two processors, one at a time.** The S1990's register 6 (&E4, &E5) picks the Z80 or the R800, and whether the BIOS,
  sub-ROM and first half of Kanji BASIC come from their ROMs or from copies in the top 64K of the memory (DRAM mode). The
  one that stops keeps its place. The machine starts on the Z80 and its BIOS starts the R800; holding 1 while it starts
  stays on the Z80. The R800's clock is 7.16 MHz; memory on its own bus costs a clock a byte and one more for a new page,
  the ROMs three more, the cartridge slots run at the old bus's pace. Its accesses to the VDP are 8 us apart.
- **Slots.** 0-0 BIOS, 0-2 the FM (and MIDI) BASIC, 0-3 the option ROM, 3-0 the memory mapper (256K or 512K), 3-1 the
  sub-ROM and Kanji BASIC, 3-2 the 64K disk ROM (MSX-DOS 2) in banks at &7FF0, 3-3 Panasonic's mapper over the whole 4 MB
  ROM, its battery-backed RAM (16K or 32K, kept with the cartridges') and the memory. Everything but the kanji font is a
  part of that one ROM, so a model needs `msx.st` or `msx.gt`, and `msx.wxfont`.
- **The disk controller** is the TC8566AF with its registers at &7FF1-&7FF5 (the disk-change lines, the output register,
  control register 1, status, FIFO).
- **Sound.** The PSG, the YM2413 (&7C, &7D) and the 8-bit PCM converter (&A4, &A5: buffered to the 15.75 kHz counter or at
  once; the port's mute silences the whole machine). Nothing is plugged into the microphone.
- **The rest.** The system timer (&E6, &E7) at 255,682 Hz, the PAUSE key (a key that locks) with its light, the switch for
  the built-in programs (a setting), and the FS-A1GT's MIDI interface (&E8-&EF: an 8251 and an 8254; what it sends goes to
  the host's MIDI file).
- There is no cassette port.

Sources: the MSX Assembly Page's R800 manual, instruction timings and port list, the machines' BIOS, and MAME's
`msx_s1990.cpp`, `panasonic08r.cpp`, `disk.cpp` and `music.cpp` (BSD-3-Clause) for the registers.

### Software run on the turbo R

From the local set of turbo R disks. "Runs" means that its title, menu or game was seen in a picture, not that it was
played through.

- **Runs:** 6th Sense, Babylon, DD Rehearsal, Destiny 2, Dewoman and Dewoman 2, Die Frage 2, Dream Fighters, Eternal
  Striker, F-Nano 2, Fantastic Attraction, Flying Windows, Fray, Gun Shot vs Festa Again, Hoippuru, Illusion City,
  Lost Word, Mechanical Brain, Mejuusa, Mistral Blue, Moon Light Saga, Multiplex, μ.Note, μSIOS, QVGDM, R2 Chaser's, Ranma,
  Saishu Boueisen, Seed of Dragon, Snooky, Space Panic, Speedline, Stage 11, Strange Theatre 2, Superiority Fighters,
  Sweet, Turbo Blaster, Turbo Booster, Welkis, Zekkotby, Zone Terra.
- **Built-in programs** (the setting "Built-in programs"): the FS-A1ST's menu and the FS-A1GT's desktop.
- **Cartridges:** A1 Spirit reaches its title.
- **Slow to start:** Mechanical Brain, R2 Chaser's and Speedline take a minute or more to load.
- **Phi and S.T.G. Special** are for MSX-DOS 2 and stop at a prompt: type the program's name.

Not running:
- **Gekikara** says that the memory mapper's BIOS isn't there. Its boot sector is an MSX-DOS 1 one, and that kernel leaves
  the extended BIOS to the kanji ROM alone. Not settled.
- **Shoulder Blade, Earth Attack and ParaDream** stop in BASIC 1.0. ParaDream's program calls `_RAMDISK`, which only Disk
  BASIC 2 has, but the disk's boot sector makes the machine start Disk BASIC 1. The first two are marked as bad dumps.

Open: the FS-A1GT's MIDI has been tested with the interface's registers only, not with a program.
