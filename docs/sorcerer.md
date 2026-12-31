# Exidy Sorcerer core

**Status (2026-12-21): working for the monitor, the ROM-PAC, snapshots, tape recording and the disk system (the Micropolis
controller boots CP/M from the 332,640-byte disks, writes and reads files back, and has write-back, savestates,
drive sounds and the disk panel; the video/disk unit's FD1793 ports and boot ROM are fitted); the cassette
interface reads real recordings (the local MP3-sourced Fastgammon tape now loads cleanly) and writes CSW
recordings.**

The core id is `sorcerer`; the launcher's maker is Exidy. Tests are tagged `[sorcerer]` (and `[local]` where they
need the local firmware or media), in `src/cores/sorcerer/tests/sorcerer_tests.cpp`.

## The machines

- **Sorcerer** (1979): the Z80 at 2.106 MHz (a 12.638 MHz crystal / 6), 16K, 32K or 48K of RAM (48K by default),
  the 4K power-on monitor in two 2K ROMs at &E000, the 8K ROM-PAC cartridge slot at &C000, and the character
  generator's fixed 128 characters in a 1K ROM at &F800. The Sorcerer II differs only in its monitor ROM, so it is
  a second `model` value using the `sorcerer2_*` firmware. (Exidy's later 4 MHz production run is not modelled:
  the core runs at 2.106 MHz for both models.) The `disk` sync setting fits the Sorcerer's disk system (MAME's
  `sorcererd` machine): the Micropolis controller and its boot ROM (with the video/disk unit's FD1793 at ports
  &28-&2B and its boot ROM at &BF00), RAM top &BBFF and CP/M's 332,640-byte disks. It is off by default.

## The hardware as emulated

**Clocks and the frame.** The video clock is 12.638 MHz; the Z80 runs at a sixth of it, 2,106,333 Hz. A frame is
261 lines of 806 dots (12.638 MHz / (806 × 261) = 60.08 Hz), with 512 × 240 dots visible: 64 characters of 8 × 8
per line, 30 lines. `refresh_rate()` is that exact rational.

**Memory.** RAM runs from &0000 to the fitted size (16K, 32K or 48K). At power-on and reset a decode circuit maps
the monitor's first 4K over &0000-&0FFF, which is how the Z80's reset vector reaches the monitor; the first read of
&E000-&EFFF puts RAM back (MAME's `rom_shadow_tap`). The 8K ROM-PAC is at &C000-&DFFF and reads &FF when empty.
The monitor is at &E000-&EFFF. The video RAM is a separate 2K at &F000-&F7FF (the monitor's scratch at
&F000-&F07F and the screen's 64 × 30 characters from &F080); the fixed character ROM is at &F800-&FBFF; the 1K of
user-defined characters (character codes 128-255) is at &FC00-&FFFF.

**Video.** Each character code selects eight bytes: from the character ROM for codes 0-127 and from the
user-defined RAM for 128-255 (the address is `&F800 | (code << 3)`, which wraps into &FC00). A bit set is a lit
dot. The picture is monochrome (P1 green-white by default, or white) on black. The `display` setting chooses the
CRT monitor (the default: `devices/video/crt_monitor`, a `c1702`-shaped profile with the Sorcerer's line and field
timing and a 512 × 240 visible area) or the clean picture. The display's aspect is 4:3, as Exidy's monitor.

**Ports.**

| Port | Read | Write |
|---|---|---|
| &FC | UART data (the received byte; data-available drops) | UART transmit data |
| &FD | UART status: bit 0 transmit buffer empty, 1 data available, 2 overrun, 3 framing, 4 parity; the rest high | UART format (data bits, stop bits, parity) |
| &FE | bit 5 vertical blank (low in blanking), bits 4-0 the selected keyboard line, active low; bits 7-6 tied high | bits 3-0 keyboard line, bit 4 cassette motor 1, bit 5 motor 2, bit 6 1200 baud (else 300), bit 7 RS232 (not emulated) |
| &FF | parallel port status (tied high: not busy) | parallel data: an 8-bit DAC (a speaker) and, if fitted, a printer |

There are no interrupts: the monitor polls the keyboard, the UART and the vertical-blank bit.

**Keyboard.** The monitor writes a line number 0-15 to port &FE and reads five keys in bits 4-0, active low. The
matrix and the keys' own legends are MAME's (`cores/sorcerer/keyboard.h`): lines 0-1 hold SHIFT, SHIFT LOCK,
CTRL, GRAPHIC, STOP, SEL, SKIP, SPACE, REPEAT and CLEAR; lines 2-11 the typewriter block and its shifted symbols;
lines 12-15 the calculator pad. SHIFT LOCK latches on each press. The on-screen keyboard has shape `sorcerer`.

**Sound.** Programs drive the speaker through the parallel port. Every write to &FF is a level into an 8-bit DAC
(`devices/sound/dac`) feeding the machine's `StereoSynth` at the CPU clock; a 1-bit speaker program sounds through
the same DAC.

**Cassette.** The AY-3-1015 UART's data and status are the ports above. The full interface follows the Exidy tape
interface board (schematic SC30-3135-1A, sheet 51). Its clock pulse generator makes 19.2 kHz, 4800, 2400 and 1200 Hz
taps from the 2.106 MHz CPU clock / 55; the encoder (`fsk_tick` in `sorcerer.cpp`) switches between them, so the
FSK is phase-continuous: at 1200 baud a 1 bit (one cycle of 1200 Hz) changes a quarter and three quarters of the
way through its 16-tick cell and a 0 bit (half a cycle of 600 Hz) changes halfway through; at 300 baud a bit is 8
cycles of 2400 Hz or 4 cycles of 1200 Hz over its 64-tick cell (8 or 16 transitions for a 1, 8 for a 0). On the
input side the comparator's edges drive a one-shot and a phase-locked loop; the core models the PLL as a cell-mean
clock recovery on a tick every 110 CPU cycles (19,148 Hz): every bit cell's transitions are symmetric about its
centre, so their mean steers the cell clock, and the cell's transition count gives the bit (1 transition is 0, 2 is
1 at 1200 baud; 8 is 0 and 16 is 1 at 300). Each decoded bit feeds the UART's NRZ input, with a low start bit,
eight data bits least significant first and two stop bits. The monitor and BASIC select 1200 baud and a motor by
writing &50 to port &FE; either motor bit starts the deck (with `auto_tape`), and clearing both lets it run down.
While the status port is polled and no byte is waiting, `accelerate_loaders` moves the tape on to the next received
byte (every bit is still decoded from the signal).

There is one deck: either motor bit plays it (the second cassette unit is not a separate deck). WAV recordings
are sliced by the core itself rather than the shared reader: the local recordings are MP3-sourced
and carry hiss on a drifting DC level, which the shared reader's tenth-of-peak hysteresis slices into extra pulses.
The core's slicer follows the DC over 20 ms, the peak over 50 ms, and switches half the recent peak either side of
zero (the band MAME's own driver cannot choose; the value was fitted against the local recording). CSW, TZX and
TAP go through the shared reader.

**Snapshots.** `sorcerer_m.cpp`'s quickload is implemented as a `snapshot` media slot (`.snp`, applied at once):
65,564 bytes, a 28-byte register header then the memory image. RAM to &DFFF, the video RAM from &F000, the
user-defined characters from &FC00 are restored (the monitor and character ROM are skipped), the registers and PC
are taken from the header, and the CPU runs from there.

**Disk system (sync setting `disk` = `Micropolis`).** The 1K boot ROM is decoded at &BC00-&BFFF over RAM (so the
monitor's RAM probe stops at &BC00 and top of RAM is &BBFF, as MAME's `sorcererd`): MAME's `diskboot.dat` at
&BC00 and the video/disk unit's `boot.bin` at &BF00. Type `GO BC00` at the monitor to boot CP/M. The Micropolis
controller is memory-mapped at &BE00-&BE03 (writes to &BE00/&BE01 are commands and reads status; &BE02/&BE03
read or write the data stream). Its command byte's top three bits select drive (bits 0-1), step (bit 0 in or
out), set write or reset. A sector is 270 bytes: &FF, the track, the sector, ten zeroes, the 256-byte data field
and a checksum byte (the 268 bytes after the marker added with carry from byte to byte, the sum CP/M's BIOS and
the boot stub check). MAME's `micropolis.cpp` models the read side and advances the sector number on every read of
&BE00 (by 3 then 4, modulo 16) so the boot and BIOS polling loops see every sector; the write side is taken from
the Sorcerer CP/M 2.2 BIOS on the local disks, which sends the whole 270-byte record to &BE02 after command 4.
The core keeps each disk as shared FM tracks of the 16 256-byte data fields (the shared `formats/sorcerer` layout),
rebuilds the 270-byte record on a read, and splits a written record back into the data field and track; write-back
reconstructs the 332,640-byte `.dsk`. The two drives are 5.25" single-sided 77-track mechanisms (`DriveActivity`,
motor and steps; `DriveLight` "Disk"). `DiskInfo` and `vitrine-cli disk-info` read the CP/M directory on track 2
(128 entries, 2K allocation blocks, tracks 0-1 the CP/M system) and list its files and free space.

The video/disk unit's FD1793 is on I/O ports &28-&2B (status/command, track, sector, data) with its control
port &2C, through the shared WD1772/FD1793 controller (`set_1793`) at the unit's 1 MHz clock. As in MAME's
driver, which marks the wiring as guesswork, port &2C bit 0 enables a /WAIT generator between data bytes (the CPU
is held until the FDC's DRQ or INTRQ), bits 2 and 3 select drive 0 or 1, and the chip is run at single density
(`dden_w(0)`). Its two drives have media slots `video_a` and `video_b` taking the shared disk formats. MAME's
`dden_w(0)` and drive-select bits are guesses, and no image for the unit's own disks is in the local set; the
working disk path is the Micropolis controller and CP/M. (MAME's second FD1793 at port &30 belongs to the
Digitrio/SCUAMON `sorcererb` variant, which is not modelled.)

## References and licences

- **MAME's Exidy Sorcerer driver**, `src/mame/exidy/sorcerer.cpp`, `sorcerer.h`, `sorcerer_m.cpp`
  (GPL-2.0-or-later, copyright-holders Kevin Thacker and Robbbert): the memory map, the ports, the keyboard
  matrix, the cassette UART and motor control, the video timing constants and the snapshot format. Ported; see
  the notice in `src/cores/sorcerer/sorcerer.cpp`, `THIRD-PARTY-NOTICES.md` and
  `licenses/MAME-sorcerer-GPL-2.0-or-later.txt`.
- **MAME's `src/lib/formats/sorc_cas.cpp`** (BSD-3-Clause, copyright-holder Robbbert): the Kansas City cassette
  encoding's baud rates and pulse lengths.
- **MAME's `src/mame/exidy/micropolis.cpp`, `micropolis.h`** (BSD-3-Clause, copyright-holder Robbbert): the
  Micropolis controller's ports, status bits, stepping and sector advance. The write protocol is from the local
  CP/M 2.2 BIOS's Micropolis routines (`CBIOS`/`BIOS` on the CP/M disk) and the disk boot stub.
- **MAME's `src/lib/formats/sorc_dsk.cpp`, `sorc_dsk.h`** (BSD-3-Clause, copyright-holder Robbbert): the
  332,640-byte disk layout (77 tracks of 16 sectors of 270 bytes, the data field at offset 13). The checksum and
  the shared-format conversion are Vitrine's, in `src/devices/storage/floppy/formats/sorcerer/`.
- **Exidy's Sorcerer Technical Manual** (1979) and the **Sorcerer II Technical Manual** (December 1979): the
  memory map, the screen's addresses and character generator, the ports, the monitor's command set (DUMP, ENTER,
  TEST, MOVE, SAVE, FILES, LOAD, GO, PP, SET), the cassette format, the keyboard and the parallel/serial ports.
- `src/devices/video/crt_monitor`, `devices/sound/dac`, `devices/sound/synth`, `devices/storage/tape` are Vitrine's
  shared devices, used as they are.

## Firmware

The host's firmware manager resolves these by SHA-1 from `tests/data/local/firmware/sorcerer/` (local only; never
committed).

| Id | File | Size | SHA-1 | Required |
|---|---|---|---|---|
| `sorcerer.exmo1_1` | `sorcerer_exmo1-1.1e` | 2048 | `72fcad6dd1ed5ec0527f967604401284d0e4b6a1` | yes (Sorcerer) |
| `sorcerer.exmo1_2` | `sorcerer_exmo1-2.2e` | 2048 | `c68bed7344091bca135e427b4793cc7d49ca01be` | yes (Sorcerer) |
| `sorcerer.exchr1` | `sorcerer_exchr-1.20d` | 1024 | `2bf07a59c506b6e0c01ec721fb7b747b20f5dced` | yes (both models) |
| `sorcerer.exm011_1` | `sorcerer2_exm011-1.1e` | 2048 | `d7e0ada64d72d33e0790690be86a36020b41fd0d` | Sorcerer II only |
| `sorcerer.exm011_2` | `sorcerer2_exm011-2.2e` | 2048 | `b94127bfe99e5dc1cf5dbbb7d1b099b0ca036cd0` | Sorcerer II only |
| `sorcerer.diskboot` | `sorcererd_diskboot.dat` | 256 | `cd1ef5fb0312cd1640e0853d2442d7d858bc3e3b` | disk setting only |
| `sorcerer.videodisk` | `sorcererd_boot.bin` | 256 | `99678e3cc4f315a0cf7d52aae511e405dc314190` | disk setting only |

`diskboot.dat` is the Micropolis boot ROM at &BC00 (MAME's `sorcererd` `diskboot` region); `boot.bin` is the
video/disk unit's boot ROM at &BF00. Both are from MAME's merged `sorcererd` set, copied to the local firmware
directory with the `sorcererd_` prefix. Both are needed when the disk setting is fitted.

The `monitor` sync setting chooses among EXMON 1.1, EXMON 1.2, DWMON 2.2A and 2.2C, DDMON 1.3, ADSMON, TVI-MON C V1.5,
ESAG 1.3/B and Standard Monitor 658 ver 1.3/C. EXMON 1.1 is the default: each model has its own dump of it. ADSMON was
written for an 80-column card, which isn't there; typing `64` gives it 64 columns. TVI-MON's disk commands have no disk unit
to talk to. The SCUAMON monitors aren't offered: they need the Digitrio or Dreamdisk hardware, or an 80-column card.

| Id | File | Size | SHA-1 | Required |
|---|---|---|---:|---|
| `sorcerer.exmon12_1` | `sorcerer2_ex1-2.1e` | 2048 | `9b8cd779019bd736595af888dc86b1ec0e7066c2` | monitor choice |
| `sorcerer.exmon12_2` | `sorcerer2_ex1-2.2e` | 2048 | `c3130a34365a1a7c5ef63188ade90a17780d7b0a` | monitor choice |
| `sorcerer.dwmon22a_1` | `sorcerer2_dwmon22a.1e` | 2048 | `6b999738c160557452fc25cbbe9339cfe651768b` | monitor choice |
| `sorcerer.dwmon22a_2` | `sorcerer2_dwmon22a.2e` | 2048 | `e687bc9669c310a3d2debb87f79d168017f35f34` | monitor choice |
| `sorcerer.dwmon22c_1` | `sorcerer2_dwmon22c.1e` | 2048 | `ebedbce7454007f5a02fafe449fd09169173d7b3` | monitor choice |
| `sorcerer.dwmon22c_2` | `sorcerer2_dwmon22c.2e` | 2048 | `7f23dd308f34b6d795d6df06f2387dfd17f69edd` | monitor choice |
| `sorcerer.ddmon13_1` | `sorcerer2_ddmon.1e` | 2048 | `c927762b29a281b7c13d59bb17ea56494c64569b` | monitor choice |
| `sorcerer.ddmon13_2` | `sorcerer2_ddmon.2e` | 2048 | `0808018830fac15cceaed8ff2b19900f77447470` | monitor choice |
| `sorcerer.adsmon_1` | `sorcerer2_adsmon.1e` | 2048 | `bdae1d87b9e8ae2cae11663acd349b9ed2387094` | monitor choice |
| `sorcerer.adsmon_2` | `sorcerer2_adsmon.2e` | 2048 | `3fc14306e83d73b9b9afd9b543566e52ba3e008f` | monitor choice |
| `sorcerer.tvimonc15_1` | `sorcerer2_tvc-1.1e` | 2048 | `3dee821270a0d83453b18baed88a024dfd0d7a6c` | monitor choice |
| `sorcerer.tvimonc15_2` | `sorcerer2_tvc-2.2e` | 2048 | `dcfd916558e3e3be22091c5558ea633c332cf6c7` | monitor choice |
| `sorcerer.esag13b_right` | `sorcererd_right.1e` | 4096 | `9263b0c5f059b70799e0704aa18437b04487e1b0` | monitor choice |
| `sorcerer.esag13b_left` | `sorcererd_left.2e` | 4096 | `e9421e8eeaa5945d0e1e5135058bfe9796db8458` | monitor choice |
| `sorcerer.smn65813c_1` | `sorcererd_13c.1e` | 2048 | `6b88f9911b897825b10f8184ddf27af5d8cbdc4d` | monitor choice |
| `sorcerer.smn65813c_2` | `sorcererd_13c.2e` | 2048 | `302096c500cc87f0441f000a01b5ddfa3c102662` | monitor choice |

## Controls

The keyboard's named controls keep the machine's legends: `Key Shift`, `Key Shift Lock`, `Key Control`, `Key
Graphic`, `Key Stop`, `Key Select`, `Key Skip`, `Key Space`, `Key Repeat`, `Key Clear`, `Key Line Feed`, `Key
Return`, `Key Underscore` (the rub-out key), `Key Semicolon`, `Key Colon`, `Key At`, `Key Minus`, `Key Caret`,
`Key Comma`, `Key Period`, `Key Slash`, `Key Left Bracket`, `Key Right Bracket`, `Key Backslash`, the digits and
letters, and the calculator pad `Key Pad 0`-`Key Pad 9`, `Key Pad Period`, `Key Pad Minus`, `Key Pad Plus`, `Key
Pad Star`, `Key Pad Slash`, `Key Pad Equals`. Transport controls: `Play Tape`, `Stop Tape`, `RTZ Tape`, `Next Tape
Block`, `Prev Tape Block`, `Record Tape`. Power: `Reset`, `Power`.

`default_bindings()` maps the PC keyboard (letters, digits and symbols to the keys with those legends; Shift, Ctrl,
CapsLock, Escape, Tab, Backspace, Return, the keypad, and Left Alt for GRAPHIC).

## Settings

Sync settings (fixed per instance): `model` (Sorcerer, SorcererII), `ram` (16, 32, 48; default 48), `auto_tape`,
`accelerate_loaders`, `printer`, `disk` (None or Micropolis; default None; fits the disk system; CP/M needs the
48K default).

Cosmetic settings: `display` (Monitor/CRT or Clean), `phosphor` (Green or White), `volume` (the parallel-port DAC).

## Media

- **Tape** (`tape` slot): WAV, CSW, TZX, and the machine's own bytes (`.tape`, `.tap`:
  `devices/storage/tape/formats/sorcerer_tape`), played at 1200 baud. The deck is a `TapeDeck` at the CPU's clock; either motor bit plays
  it and the UART reads it. `Record Tape` records what the UART sends (its transmitter: a holding register, TBMT,
  start, 8 data and 2 stop bits) as the cassette's phase-continuous FSK on the decoder's own 19.1 kHz tick: at 1200
  baud a 1 bit changes a quarter and three quarters of the way through its 16-tick cell and a 0 bit halfway; at 300
  baud a bit is 8 cycles of 2400 Hz or 4 cycles of 1200 Hz over its 64-tick cell. Between bytes the mark tone runs
  on, which is the leader. The recording is written back as CSW. The transport controls work; `DriveLight` shows the tape.
- **ROM-PAC** (`rom` slot, `.bin`/`.rom`): an 8K image of &C000-&DFFF. Standard BASIC in the local TOSEC set is
  four 2K files; join them in order (the test does). Extended BASIC is a single 8K image. With a ROM-PAC in, the
  monitor's `PP` command jumps to it (BASIC's `READY`); the monitor's power-on check for the PAC runs only before
  media are inserted.
- **Snapshot** (`snapshot` slot, `.snp`, applied at once): MAME's format, for the TOSEC snapshots.
- **Disk** (`drive_a`, `drive_b` slots, `.dsk`): the Micropolis controller's two drives, 332,640-byte CP/M disks
  (77 tracks of 16 sectors of 270 bytes). `cpm.zip` has two CP/M system disks; `Inc. v2.1` is in the local TOSEC
  set. Writes come back as a `.dsk` image through `MediaBay::written`, are kept in savestates, and
  `vitrine-cli disk-info` lists the CP/M catalogue (geometry, files and free space). The video/disk unit has
  `video_a` and `video_b` slots for its drives, taking the shared disk formats (no local image for the unit).

## Tests and results

`vitrine_tests.exe "[sorcerer]"`: **19 cases, 3584 assertions, all pass** (2026-12-21, local firmware and
media). `[sorcerer-format]`: **3 cases, 7 assertions, all pass** (the shared Sorcerer image format).

- both models boot to the monitor's prompt (local firmware);
- the monitor answers `DU 0`, and Standard BASIC in a joined ROM-PAC answers `PRINT 6*7` (`42`);
- a run is deterministic and a savestate at frame 100 replays it;
- the local Fastgammon WAV is parsed into a tape block;
- BASIC's `CLOAD` turns the motor on, the deck plays and the UART receives the recording;
- **Fastgammon loads from the local recording with no CRC error**: `CLOAD` finds the monitor machine-code file
  (`FGAM`, &1980 bytes from &01F0) and leaves its banner (`> > > F A S T G A M M O N > > >`) in RAM at &1500;
- the Galaxian `.snp` restores a picture and a program counter, and the state round-trips;
- Extended BASIC in an 8K ROM-PAC starts (`READY`);
- the CRT monitor locks and shows the prompt;
- **CP/M boots from `cpm disk1.dsk`**: `GO BC00` brings up `45K CP/M VERS 1.42/3`, `DIR` lists the files,
  `DriveActivity` shows the drive running and stepping, `DiskInfo` reports the CP/M catalogue, and `SAVE 1
  TEST.DAT` writes a file that appears in `MediaBay::written`, in the analysed image, and in `DIR TEST.DAT` on
  a fresh machine booted from the written disk (local);
- **a program runs from disk**: `MAZE.COM` asks for its level and draws the maze (local); the picture was dumped
  with `vitrine-cli run ... --dump` and checked: the title `*** The Amazing Maze *** by Brian Wyvill. Time:` and
  the maze graphics;
- **the disk interface is deterministic and its savestates replay** (a state saved after CP/M boots replays to
  the same digest on a second machine and after loading);
- **tape SAVE and CSAVE round trips**: the monitor's `SAVE` of 256 bytes at 1200 baud and at 300 (`SET T=1`), and
  BASIC's `CSAVE`, written to a blank tape, load back into a fresh machine byte for byte;
- **a tape save interrupted by a savestate**: loading halfway through and continuing produces the same CSW as a
  continuous save;
- **a written disk is part of the savestate**: loading a state saved before `SAVE` drops the write, and loading
  the state saved after it brings the written file back (local);
- **the video/disk unit is fitted**: the boot ROMs are at &BC00 and &BF00, its two drives and media slots exist,
  and a disk inserted into `video_a` appears in the drive list and the disk panel (local).

Checked by hand: `vitrine-cli disk-info` on `cpm.zip` reports 77 cylinders, 1 side, CP/M, 16 sectors of 256 bytes
per track, 36K free and the 36 files (`DISKCOPY.COM`, `PIP.COM`, `MAZE.COM`, `MBASIC.COM`...). A Lua-driven
`vitrine-cli run --sync disk=Micropolis --setting display=Clean --dump` booted CP/M, typed `MAZE` and `0`, and the
final PNG showed the maze.

## Notes

- ~~**The local tape's CRC.**~~ **Done 2026-12-21: the recording was not damaged.** The fault was the core's
  decoder: it expected MAME's bit-aligned waveform (a half-cycle of 8 ticks for a 1 and 16 for a 0, with a change
  at every bit boundary). The Sorcerer's own tape interface encoder is phase-continuous (schematic SC30-3135-1A,
  sheet 51: the free-running clock taps make a 1 bit change at a quarter and three quarters of its cell and a 0
  bit halfway), so the recording's half-cycles fall at 7-9, 10-12 and 17-19 ticks — 8, the 12-tick boundary
  between a 0 and a 1, and 16 — and a fixed threshold on them misreads bits. Decoding the recording offline with
  the hardware's phase-continuous model and a clock-recovery PLL gives both copies byte-for-byte identical
  (0 differences), the 16-byte header's checksum, and all 26 data blocks' checksums (length &1980 = 6,528 bytes:
  twenty-five 256-byte blocks and a final 128-byte block; the stored checksum is -(sum of bytes + count) mod 256). The core now models that PLL and encodes
  recordings the same way; the CLOAD/LIST test is no longer hidden and reads the loaded machine-code banner.

## Open items

In the issue tracker, under [`core: sorcerer`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+sorcerer%22).

## Decisions

- **No interrupts.** The machine has no periodic interrupt, so `FlagI` stays false; the monitor polls.
- **The ROM-PAC boots through the monitor's `PP` command**, because Vitrine inserts media after the core is
  created and the monitor's power-on PAC check has already run. The test types `PP`.
- **The WAV slicer is the core's own** because the shared reader's hysteresis cannot follow the local MP3-sourced
  recordings; the band is half the recent peak (fitted against Fastgammon, where it minimises the two copies'
  differences). Other formats use the shared reader.
- **The cassette decoder recovers the bit clock with a cell-mean PLL**, modelling the tape interface board's
  phase-locked loop, instead of MAME's fixed interval threshold: every bit cell's transitions are symmetric about
  its centre, so their mean steers a fixed-point cell clock and the transition count per cell gives the bit. The
  encoder writes the same phase-continuous FSK the board's clock taps make, so the core's own recordings round-trip
  at 1200 and 300 baud.
- **The display defaults to the CRT monitor**, with a clean mode offered as a cosmetic setting.
- **The disk system is one sync setting (`disk`: None/Micropolis), off by default.** On, it fits MAME's
  `sorcererd` machine: the Micropolis controller, the 1K boot ROM at &BC00-&BFFF (diskboot and the video unit's
  boot.bin), the FD1793 ports at &28-&2B with the &2C control/wait port, and RAM top &BBFF (the boot ROM decode
  stops the monitor's RAM probe at &BC00). CP/M needs the default 48K.
- **The Micropolis controller keeps MAME's sector advance on status reads** (3 then 4, modulo 16), because the
  boot ROM and CP/M BIOS poll &BE00 for a sector number; the 270-byte record is rebuilt from the 256-byte data
  field with the CP/M checksum (ADC with carry). The write protocol (command 4, the 270 bytes, the drive's track
  and the latched sector) is from the disk's own CP/M BIOS, which MAME's driver does not implement; write-back
  touches the shared FM tracks, and the shared Sorcerer format rebuilds the 332,640-byte image.
- **The shared Sorcerer format stores the 256-byte data fields in FM sectors** (IDs 0-15, 256 bytes, 77 tracks)
  so `disk-info`, the disk panel and the shared analysis read the disk; the eight sectors of `cpm disk2.dsk`
  whose stored checksum byte disagrees with CP/M's sum are normalised to CP/M's checksum if that disk is written
  back. The Micropolis controller itself never looks at the FM framing: it synthesises the 270-byte record.
- **The drives are reported as `5.25inch`** in `DriveActivity` (MAME's legacy floppy interface tags them 8"; the
  drive-sound kinds offered are 3", 3.5" and 5.25"), with 20 ms steps for the Micropolis software stepping and
  6 ms for the FD1793.
- **The video/disk unit's FD1793 is wired as MAME guesses**: single density, port &2C bit 0 the /WAIT generator,
  bits 2/3 the drive select, and two 77-track drives on video media slots. The second FD1793 at port &30 in
  MAME's `sorcererb` (Digitrio/SCUAMON) variant is not modelled.
- **The disk setting needs both boot ROMs** (`sorcerer.diskboot` and `sorcerer.videodisk`), declared optional so
  the tape/ROM tests still run without them; the CP/M tests skip when either is absent.
