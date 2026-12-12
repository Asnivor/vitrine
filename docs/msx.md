# MSX

The MSX1: core id `msx`. Vitrine's own core, with two new shared pieces: the **SCC** (`src/devices/sound/scc`) and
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
  - Konami, Konami with SCC (the SCC heard), ASCII 8K and 16K;
  - ASCII 8K/16K with battery RAM (kept per game, in one file by the ROM's hash);
  - R-Type, Cross Blaim, Harry Fox;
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
- **Tape:** Play, Stop, RTZ, Next/Prev Block, Record.
- **Power:** Reset, Power.

The PC keyboard binds by position. Graph is Left Alt, Code is Right Alt, Select is End, Stop is Page Down. F1-F5
are left to the host's hotkeys, and are on the on-screen keyboard.

## 7. Settings

- **Sync:** model, BIOS (Automatic/Original/C-BIOS), memory, video standard, sound chip, each cartridge slot's
  mapper, VDP access timing, auto tape, loader acceleration, flash loading, disk drives (None/1/2, default 1),
  printer.
- **Cosmetic:** palette, signal (clean or composite), PSG, SCC and click volumes.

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

- MSX2 (the V9938, the sub-ROM, the RTC, memory mappers), MSX2+ and turbo R.
- **More mappers:** Konami's SCC+ (Snatcher's sound cartridge), Game Master 2, Zemina's, Panasoft, the Konami
  synthesiser's DAC.
- **Cartridges still failing** (good dumps): Harry Fox MSX Special, Ski Command [a2] and Soukoban (no header), Scope
  On.
- **Disks that crash** back to the banner: Hype, Demonia, Pacman 84 (of the sample).
- **Other disk interfaces:** National/Panasonic's at &7FB8, Spectravideo's SVI-738, Toshiba's. A DMK image format.
- **Loader acceleration's other loops:** the header search at &1B34 and the level waits that check STOP. Today's
  acceleration covers the two timing loops.
- **The printer port:** no character set translation.
- **More on-screen keyboard layouts:** per maker (the Spectravideo's joystick-shaped cursor keys, the Philips's
  separate cursor block).

## 11. Decisions

- **Regions, not machines.** The models are regions. An MSX1's differences are its BIOS and slot layout, and the
  firmware ids take each region's machines' dumps.
- **A disk drive by default.** Disk drives default to one (the disk ROM in 3-3, the RAM in 3-2), as most disk software expects.
  "None" gives the full 28815 bytes for tape software.
- **Cartridges power-cycle.** A cartridge change powers the machine on again: a cartridge changed with the power on
  would crash a real MSX.
- **Battery RAM file.** All games' battery RAM is kept in one SaveRam file keyed by ROM hash, since the host restores
  SaveRam only at start-up.
