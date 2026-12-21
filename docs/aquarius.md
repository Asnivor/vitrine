# Mattel Aquarius

**Status: working.** The three models boot to the start screen, BASIC answers typed lines, the TEA1002 colours and
the 44 x 29 character display are drawn, the software scrambler runs TOSEC cartridge games, the Mini Expander's
AY-3-8910 and hand controllers work, `.caq`/WAV/CSW cassettes load through `CLOAD` (accelerated or in real time),
savestates replay exactly, and the debug services pass the `[allcores]` tests. **The Quick Disk** (Radofin's
cartridge, a sync setting) works: AQ-DOS formats a blank disk, saves a BASIC program, lists it and loads it back to
run. Open items are at the end.

## The machines

| Model (`model`) | Machine | Video | ROMs |
|---|---|---|---|
| `NTSC` (default) | Mattel Aquarius, 60 Hz | 262 lines, crystal / 458 / 262 ≈ 59.66 Hz | S1 8K BASIC (`aq.u2`) and the 2K character ROM (`aq2.u5`) |
| `PAL` | Mattel Aquarius, 50 Hz | 312 lines, ≈ 50.10 Hz | the same |
| `II` | Radofin Aquarius II | 262 lines, 60 Hz | S2 8K BASIC (`aq_s2.u2`) at &0000 and its 4K extension (`aq2_2.rom`) at &2000, plus the character ROM |

The Aquarius II's extra ROM makes 12K of system ROM. Its typewriter keyboard is electrically the same 8 x 6 matrix
as the Aquarius's; the core uses the same matrix and the same key names. Its RAM (the real machine has 20K) is the
2K base RAM plus the RAM cartridge selected in the Mini Expander (16K by default), as in MAME's `aquarius2`.
Martin van der Steenoven's Aquarius II page (saved in `tools/newcores/ref/aquarius/docs/`) agrees: Radofin's "chess"
design, sold by Radofin itself after Mattel left computers, the same 3.5 MHz Z80, 4K of RAM and character set, with
Extended BASIC built into ROM and a 16K RAM cartridge in the box (20K in all). It behaves exactly as an Aquarius with
the Extended BASIC cartridge. Its full-sized keyboard has a real space bar, and its reset switch sits beside the
power switch. The on-screen keyboard still shows the Aquarius's rubber keys for it (an open item).

## The hardware as emulated

### The CPU and the frame

- A Z80 at 3,579,545 Hz (the 7.15909 MHz crystal / 2), Vitrine's `devices::Z80`, cycle-stepped.
- MAME's raw screen parameters: 458 dots a line at the crystal, 262 lines (NTSC) or 312 (PAL). Two dots a CPU
  cycle, so a line is exactly 229 CPU cycles and a frame is 59,998 (NTSC) or 71,448 (PAL) cycles. The frame rate is
  `7159090 / (458 * lines)`: 59.66 Hz and 50.10 Hz.
- **No video contention is emulated.** MAME's driver subtracts 4 cycles from the CPU at each scanline
  (`adjust_icount(-4)`) and its own comment says the video timing "seems to be some contention involved" without
  knowing what. That is a fudge, not a measurement, so this core runs the full 229 cycles a line. A program that
  races the raster may therefore see a slightly different number of instructions a line than on a real machine.
  Everything timed by the vertical-sync port still lands on the right line, because the line is a fixed 229 CPU
  cycles.

### The memory map

| Address | Normal | With port &FD bit 0 set (CP/M) |
|---|---|---|
| &0000-&2FFF | system ROM: 8K BASIC at &0000, the Aquarius II's 4K at &2000 (zeros on the others) | the ROM cartridge, scrambler included |
| &3000-&33FF | 1K character RAM | — |
| &3400-&37FF | 1K colour RAM | — |
| &3800-&3FFF | 2K user RAM | — |
| &4000-&BFFF | expansion `MREQ`: RAM cartridge (4K, 16K or 32K; open bus past it) | the same |
| &C000-&FFFF | expansion `/CE`: ROM cartridge, its ROM mirrored through the 16K window | system ROM at &C000, character RAM at &F000, colour RAM at &F400, user RAM at &F800 |

Reads and writes on the expansion bus are XORed with the **software scrambler** (port &FF). A RAM cartridge
therefore behaves normally (write and read XOR cancel), while a ROM cartridge's key, computed by the system ROM
from the cartridge's header at &E011 and written to &FF just before its jump to &E010, turns the scrambled image
into code. Power-on RAM is all zeros, the fixed pattern MAME gives it; the state includes all of it.

Ports (the low byte selects; A15-A8 are ignored except on &FF):

| Port | Read | Write |
|---|---|---|
| &FC | cassette input, bit 0 (the same pin as the speaker) | bit 0: speaker and cassette output |
| &FD | vertical sync, bit 0 (0 on lines 0-15 and 216+, 1 on 16-215, MAME's window) | bit 0: the lower/upper 16K swap |
| &FE | printer clear to send (always 1: ready) | printer serial output (ignored: the thermal printer is out of scope) |
| &FF | the 8 x 6 keyboard matrix, a row for each low A8-A15 line | the scrambler's key |
| &F6 | the Mini Expander's AY-3-8910 data | its data |
| &F7 | — | its register number |

### The picture

The display is 44 x 29 character cells of 8 x 8: a 40 x 25 text area and a two-cell border all round. Every
border cell shows the first character cell's character and colour. A colour byte is foreground in its high nibble
and background in its low one; a set bit in the character ROM is foreground. The 2K character ROM supplies all 256
glyphs. The picture is drawn from the RAM at the end of each frame, as MAME's `screen_update_aquarius` does, into
a 352 x 232 buffer.

The TEA1002's 16 colours are a shared component, `src/devices/video/tea1002/` (its palette table, README and
test). While it waits for RETURN the start-up screen cycles its paper colour (green, light blue-green, yellow)
with black text, as the dumped PNGs show; the boot test accepts any of the three.

### Aspect

A TV shows its full raster in 4:3. With 458 x 262 (NTSC) dots a pixel is 0.763 as wide as it is high, so the
352 x 232 picture displays as 352 x 304. On PAL the raster is 458 x 312, a pixel is 0.908 as wide, and the same
picture displays as 352 x 256. `VideoView` carries those virtual sizes; the picture keeps the machine's border.

### Sound

- The one-bit speaker on port &FC through `devices::StereoSynth` at the CPU clock, band-limited.
- The Mini Expander's AY-3-8910 at 1,789,773 Hz (the CPU clock / 2) on ports &F6/&F7, the same `StereoSynth`.
  The Mini Expander is fitted by default.
- Cosmetic volumes for each.

### Input

- The 48 rubber keys, by their legends: `Key A`...`Key Z`, `Key 0`...`Key 9`, `Key Minus`, `Key Equals`, `Key Backspace`, `Key Colon`,
  `Key Semicolon`, `Key Comma`, `Key Period`, `Key Slash` (the `/` `^` key), `Key Shift`, `Key Ctrl`, `Key Return`, `Key Space`, and `RST`
  (a reset).
- The on-screen keyboard (`.osk.aquarius`) is the real four rows: RST and the number row (`- _`, `= +`, `← \` at
  its right), CTL and QWERTY (`; @` at its right), SHIFT and ASDF (`/ ^` at its right), SPACE and ZXCV
  (`, <`, `. >`, `: *` and the wide RETURN at its right). Its CTL keywords are printed above the keys.
- The Mini Expander's two hand controllers: `P1 Up`/`Down`/`Left`/`Right`, `P1 Button 1`...`P1 Button 6`, and the
  same for `P2`. The disc is read through the AY's ports A and B with MAME's active-low masks; a diagonal is two
  directions at once (the 16-way disc's intermediate positions are not reachable from four buttons).
- Tape transport: `Play Tape`, `Stop Tape`, `RTZ Tape`, `Next Tape Block`, `Prev Tape Block`, `Record Tape`.
- `Reset` and `Power` console controls beside the machine's own RST key. RST holds the CPU in reset while it is
  pressed and restarts the machine on release; a cartridge inserted while running also resets the machine, so the
  system ROM finds it.

### Cartridges and the Mini Expander

- ROM cartridges (`.bin`/`.rom`): 4K, 8K or 16K, in the 16K window at &C000, with the scrambler. MAME's ROM
  device mirrors a smaller ROM through the window, which is what makes an 8K cartridge's header land at &E000
  where the system ROM looks for it.
- RAM cartridges: none, 4K, 16K or 32K at &4000-&BFFF. The Mini Expander holds the ROM cartridge in its first
  slot and the RAM cartridge in its second, as MAME's `cfg_ram16` does; **16K is the default**, as in MAME.
- The Mini Expander adds the AY-3-8910 and the two hand controllers.

### The Quick Disk

With the `quick_disk` sync setting, Radofin's Quick Disk cartridge is fitted: AQ-DOS 1.02 (8K, through the
cartridge port's scrambler like any cartridge, mirrored over &C000-&FFFF, so its header is at &E000) in place of a ROM
cartridge, and two Mitsumi 2.8" Quick Disk drives, each behind a Z80 SIO at &E4-&E7 (drive 1) and &E8-&EB (drive 2).
The drive, its images and the SIO are shared with the Sharp MZ's Quick Disk:
[`devices/storage/quickdisk`](../src/devices/storage/quickdisk/README.md) and
[`devices/io/z80sio`](../src/devices/io/z80sio/README.md). AQ-DOS's own code settled how the cartridge works (see the
open items' notes below): its sync characters are &55 &7E, its blocks start with an &AA mark, and its INIT erases
the spiral with the SIO's Send Break before writing each sector's header and data. A formatted disk holds 49,920
bytes. The drives turn as a small drive's motor for the drive sounds (`DriveActivity`, "3inch"), and the drive light
shows "Quick Disk" while a motor runs.

## Firmware

| Id | File | SHA-1 | Size | Use |
|---|---|---|---|---|
| `aquarius.rom` | `aquarius_aq.u2` | `58019da049b611a07adc6456cc9d77d92423d62a` | 8192 | the S1 8K system ROM (NTSC and PAL) |
| `aquarius.char` | `aquarius_aq2.u5` | `3588c0267c67dfbbda615bcf8dc3d3a5c5bd815a` | 2048 | the character ROM |
| `aquarius.rom_s2` | `aquarius_aq_s2.u2` | `02c8ee11e911d1aa346812492d14284b6870cb3e` | 8192 | the S2 system ROM (Aquarius II) |
| `aquarius.aq2_2` | `aquarius2_aq2_2.rom` | `6ee8571a93b9b371dfdd26334ae886a69c5b3daf` | 4096 | the Aquarius II's extension at &2000 |
| `aquarius.aqdos` | `aquarius_qdisk_qd1_02.bin` | `5520ed2aa36ae6ff2cd7d9b496590b877d388396` | 8192 | the Quick Disk cartridge's AQ-DOS 1.02 (V1.01, `aquarius_qdisk_qd1_01.bin`, `94a0a0e947d44ffb1139e2776b4f7cf59a21b875`, is acceptable); MAME's `aquarius_cart` list, entry `qdisk` |

The first two are required; the Aquarius II's two are optional (a test or the manager skips/fails the model
without them). They are local only: `tests/data/local/firmware/aquarius/`, never committed.

## Settings

**Sync** (fixed per instance): `model` (`NTSC`, `PAL`, `II`), `ram_cart` (`None`, `4K`, `16K`, `32K`; default
`16K`), `mini_expander` (default true), `quick_disk` (default false), `accelerate_loaders` (default true).

**Cosmetic**: `speaker_volume` (0-100, default 75), `ay_volume` (0-100, default 75).

## Media

- `cartridge`: `.bin`, `.rom` (4K/8K/16K). A bad size is refused with a message.
- `quick_disk_1`, `quick_disk_2` (with `quick_disk`): `.qd` (FlashFloppy's raw spiral), `.qdf` and `.mzq` (the
  MZ's). A written disk comes back through write-back and goes into savestates, as a `.qd` (or `.qdf`). No Aquarius
  Quick Disk images are known to survive; FlashFloppy's blank (`tests/data/local/quickdisk/Blank.qd`, or the core's
  own `blank_quick_disk()`) is formatted by AQ-DOS's `INIT,1`.
- `tape`: `.caq` (MAME's `aquarius_caq.cpp` modulation: 12-byte leader per block, start bit, eight data bits MSB
  first, two stop bits, 900 Hz for 0 and 1800 Hz for 1, two sine cycles a bit), plus WAV and CSW through the shared
  tape readers. `Record Tape` records a CSW.
- The ROM's CLOAD bit reader is at &1B62 in both the S1 and S2 ROMs (found by its byte signature). With
  `accelerate_loaders` on, the two wait loops and the two counting loops skip to the signal's next edge while the
  tape moves on, so every bit's count in A is what a real-time load gives. The test loads
  `Window (2000)(-)(PD).caq`: 95 frames accelerated, 1,555 frames real time, identical RAM.

## Tests and results

`src/cores/aquarius/tests/aquarius_tests.cpp`, tag `[aquarius]` (local-file tests say `(local)` and skip when the
files are absent):

- each model boots to "BASIC / Press RETURN key to start" (`[local]`);
- `PRINT 6*7` answers 42 on all three models;
- a run is deterministic and a savestate halfway replays it; a state round-trips;
- the on-screen keyboard's four rows, key count, wide keys and legends;
- the Mini Expander's hand controllers' direction and button codes (MAME's masks);
- the speaker plays `SOUND(2000,20)`; Astrosmash started with P1 Button 1 drives the AY and it is heard;
- Astrosmash (16K) and Zero-In (8K) boot through the scrambler to their title screens;
- RST returns to the start screen;
- a WAV cassette is read and the deck plays and stops;
- `CLOAD` loads `Window .caq`, accelerated and real-time, with identical memory; and the two-side Cute Cubes
  tape loads side 1, asks for side 2, and runs the game ("ARRANGE THE CUBES...");
- `[quickdisk]`: AQ-DOS boots ("AQUARIUS DOS BASIC V1.02"), `INIT,1` formats a blank disk, `SAVE "TEST",1` saves a
  program, `DIR,1` lists it ("test 2 000D", "49920 BYTES AVAILABLE ON DISK."), `LOAD "TEST",1` loads it ("test 02
  38F9-3905 0402") and `RUN` prints 42 (checked in a dumped picture too); the written disk comes out as a `.qd`; and a
  savestate taken halfway through formatting replays to the same machine and the same disk.

Results (2026-12-14): `vitrine_tests "[aquarius]"` — 16 cases, 996 assertions, all pass; `[tea1002]` — all pass;
`[allcores]` (the debugger on every core) — all pass; `vitrine-cli verify-determinism --core aquarius` — PASS; the
full `ctest -j 3` suite — 1267 of 1267 tests passed (3539 s).
A 600-frame NTSC run dumps a 10.057 s WAV (60 Hz); PAL is 11.97 s at 50 Hz. The frame dumps were opened and
checked: the start screen cycling its yellow/green/teal paper with black text, Astrosmash's teal "AQUARIUS HOME COMPUTER SYSTEM /
ASTROSMAH / © 1982 MATTEL ELECTRONICS", Night Stalker's title and Zero-In's title, all with the machine's border.

## References and licences

- MAME `src/mame/mattel/aquarius.cpp`, `aquarius.h`, `aquarius_v.cpp`, `src/devices/video/tea1002.cpp`,
  `src/devices/bus/aquarius/{slot,rom,ram,mini}.cpp`, `src/lib/formats/aquarius_caq.cpp`, all BSD-3-Clause:
  the memory map and its swap, the ports, the keyboard matrix, the display and border, the TEA1002 tables, the
  cartridge and Mini Expander wiring and input masks, and the cassette modulation. Notices:
  `licenses/MAME-aquarius-BSD-3-Clause.txt` and `THIRD-PARTY-NOTICES.md`.
- *Aquarius Guide to Home Computing* (the owner's manual: the keyboard, the character set, the colour codes, the
  BASIC SOUND statement), *Aquarius Data Recorder Full-Manual* (CSAVE and CLOAD) and the *Aquarius Extended BASIC
  Manual*, in the reference set. Used for behaviour and the keyboard layout; no code.
- The MAME sources were also the reference for the start-up screen's colours and the cartridge header flow; the
  local TOSEC dumps and WAV recordings were used to check the cassette timing (544 µs and 272 µs half-periods).

## Checked against Martin van der Steenoven's technical pages (2026-12-14)

The user saved his Tech Info pages into `tools/newcores/ref/aquarius/docs/` (the I/O ports from Mattel's and Radofin's
specification, the memory layout and system variables, the 44-pin extension bus, the cartridge recognition, the
AY-3-8910 and the hand controllers). The core agrees with them:

- **The hand controllers**: the six buttons' codes (K1-K6: &BF, &7B, &5F, &DF, &7D, &7E) and the disc's sixteen
  positions (P1 = &FD on the right, P5 = &FE down, P9 = &F7 left, P13 = &FB up, clockwise; the diagonals P4, P8,
  P12, P16 are two of those bits together) match `kPadButtons` and `kPadDirections`. The positions between them
  (P2, P3, P6...) also ground D4; four direction buttons can't reach them (an open item below).
- **The ports**: the AY's register select at &F7 and data at &F6; &FC the cassette and sound bit; &FD the CP/M
  memory swap (write) and vertical sync (read: 12.8 ms of active scan, then 3.6 ms on PAL, 2.8 ms on NTSC); &FE the
  1200-baud printer bit (which reset clears, so software must write a 1 first) and its clear-to-send; &FF the
  scramble code (write) and the keyboard (read). The cassette is 1 start bit, 8 data bits and 2 stop bits, a mark
  two cycles of 0.6 ms and a space two of 1.2 ms, after 16 sync bytes of &FF.
- **The floppy ports**: Mattel's specification lists &E8-&EA for the floppy disk interface, but AQ-DOS itself settles
  it. Descrambled (its scramble code is &B3, worked out as the ROM Recognition page describes), `qd1_02.bin` reads
  and writes &E6/&E7 for drive 1 and &EA/&EB for drive 2 (the MC6852's two registers, 18 and 10 writes to each
  pair), choosing the drive by loading C with &E6 or &EA. That is MAME's decoding; the specification's range was
  approximate.

## Open items

- **The tape round trip works** (2026-12-21): a BASIC CSAVE to a blank tape loads back by name and runs (the test,
  `[aquarius]`, had been hidden because it stopped the tape at "Found:"). The recording's half-periods are 295/590 us
  where real tapes have 272/544: the ROM's loops run about 8% slower than on the machine, worth checking against the
  missing video contention's opposite (something slowing the CPU).
- **The Aquarius II's own on-screen keyboard**: a typewriter layout with a space bar, in place of the Aquarius's
  rubber keys (same matrix, so only the layout and style change). A photograph is needed for its rows.
- **The Quick Disk: notes and what's left** (built 2026-12-14, see "The Quick Disk" above). Radofin's Aquarius Quick Disk was a cartridge holding AQ-DOS (V1.01 and V1.02,
  8K each: `qd1_01.bin`, `qd1_02.bin` in MAME's `aquarius_cart` list, entry `qdisk`, local under
  `tests/data/local/aquarius/mame-sl/`) and, **by AQ-DOS's own code, a Z80 SIO** (MAME's `qdisk.cpp` says an MC6852
  at &E6-&E7 and leaves the drive unemulated; AQ-DOS disagrees). Descrambled (code &B3), AQ-DOS uses &E4-&E7 for
  drive 1 (channel A data, channel B data, A control, B control) and &E8-&EB for drive 2, and its register writes
  are Z80 SIO ones: a 13-byte `OTIR` table at &EFE2 (`98 04 10 01 00 03 D8 06 55 07 7E 05 E4`: channel reset with
  CRC reset, WR4 x1 clock and 16-bit bisync, no interrupts, WR3 receive 8 bits with auto enables and hunt, sync
  characters &55 &7E, WR5 DTR, transmit 8 bits and CRC-16); `05 80` to channel B's control for the motor (DTR B);
  `10` then RR0 bit 3 for DCD. That is the same circuit as Sharp's MZ-1E14 Quick Disk interface (Bernd
  Krueger-Knauber's disassembly, `tools/newcores/ref/mz/docs/idealine/mz-1e14asm/`), whose comments give the
  wiring: channel A's RxD and RxC from the drive's read data and its recovered clock, TxD to write data, TxC at
  6.5 MHz / 64 (101,562.5 bit/s), CTS A from write protect, RTS A to write gate, DCD A from the disk-in (head set)
  switch, DCD B from HOME (the head at the spiral's start), DTR B to motor on. Only the sync characters differ (the
  MZ uses &16 &16). The drive is a Mitsumi 2.8" Quick Disk: one spiral track, MFM, about 64K a side, 423 rpm.
  AQ-DOS adds `DIR`, `INIT`, `SAVE`, `LOAD`, `KILL`, `WRITE` (a machine-code block, e.g. `WRITE "CODE", 1, 3900,
  39A0, 3900`: name, drive, start, end, execution address) and `DISKCOPY` (it prompts for the file and both drives);
  a formatted side holds 20 sectors of 2.5K, read and written in order, with a seek of up to about 8 s (Martin van
  der Steenoven's Quick Disk page, saved by the user in `tools/newcores/ref/aquarius/docs/`). No Aquarius Quick Disk
  images are public (only collectors' disks survive, undumped), but a blank disk that AQ-DOS formats itself tests
  the whole path: `INIT, 1`, `DIR, 1`, then `SAVE "TEST", 1`, `NEW`, `LOAD "TEST", 1` and `KILL "TEST", 1`. The
  image format to use is FlashFloppy's `.qd` (Keir Fraser, public domain under the Unlicense, so its reader may be
  ported): an 8-byte header ("QD" at offset 3), a track table at 512 (offset, length, and the read/write window's
  start and end), and the spiral's raw MFM bits at a 4.917 us cell. Its `src/image/qd.c`, the drive's 10- and
  12-pin Mitsumi signals (/Write Data, Write Gate, /Motor On, Read Data, /Ready, /Media Sw, /Reset, /Write Protect)
  and its `Blank.qd` (200K) are in `G:\Repos\vitrine-wt\tools\newcores\ref\quickdisk\`, with the blank also in
  `tests/data/local/quickdisk/`. FlashFloppy's Quick Disk firmware is tested with the MZ-800, so the same drive
  model and format serve both. Left: no real Aquarius Quick Disk has been tried (none survive publicly), DISKCOPY and
  KILL are untested, and the drive's mechanical timings beyond the recording window are a model, not measured.
- **Video contention** (see above): not modelled, because the reference's value is a fudge. It would need a
  measurement on a real machine; the raster-timed writes are also not modelled (the frame is composed at its end,
  as in MAME).
- The thermal printer's output is a stub: &FE reads ready and writes are discarded. The printer's own serial
  protocol is not modelled; this is out of the brief's scope.
- CP/M's swapped map is implemented but no CP/M boot disk or program is in the local set, so the swap is only
  tested by the map's wiring, not by running CP/M.
- Only one of the TOSEC two-side games (Cute Cubes) is exercised end to end; the others' side 2 alone does not
  complete (their side 1 is a BASIC loader that asks for side 2, as Cute Cubes's does), so they would need the same
  two-step load to be covered individually if a regression were suspected.
- The 4K and 32K RAM cartridges have no local image to test; 16K is tested by every default run (the base RAM
  test), 4K/32K only by construction.
- The 16-way disc's intermediate positions (MAME's 16 logical inputs) cannot be reached from four direction
  buttons; the eight cardinals/diagonals are.
- No composite/TV-filter cosmetic view (the palette is the clean TEA1002 RGB), and no monitor bezel choice: the
  Aquarius had no monitor of its own, so it always gets the TV bezel.
- `.caq` is recognised by its extension; a `.bin`-named `.caq` would be rejected by the shared tape reader. MAME
  identifies it by modulation; that could be added to the shared tape formats if another machine needs it.

## Decisions

1. **The TEA1002 is a shared component**, `src/devices/video/tea1002/`, not a table inside the core: the palette
   and its derivation are machine-independent (the encoder was used by other British machines of the period) and
   the component has its own README and test. The 16 RGB values are written out rather than computed with
   floating point, so the picture is identical on every platform (the frame digest includes video).
2. **The S1 ROM is the Aquarius's and the S2 + extension ROMs are the Aquarius II's**, following the brief's
   firmware table rather than MAME's default of S2 on every model.
3. **The RAM cartridge defaults to 16K**, MAME's `cfg_ram16` default for the Mini Expander's second slot; the
   hardware's own default was no cartridge. The setting is per model (`ram_cart`, `mini_expander`).
4. **ROM and RAM cartridges coexist** in the model even when the Mini Expander is off; the real single port could
   hold only one, but this keeps a game and its RAM working from the settings without media juggling.
5. **Aspect from the full raster**, not from MAME's 4:3 stretch of the visible rectangle: 352 x 304 NTSC and
   352 x 256 PAL, as derived above.
6. **No video contention** is claimed; the MAME value is explicitly a guess and the core documents the omission.
7. **RST is a keyboard button and a held reset**; `Reset` and `Power` are console controls. RST is bound to the
   host's Delete key rather than Escape, because Escape opens the GUI's menu.
8. **Loader acceleration skips to the signal's edges** in the ROM's own loops, preserving each bit's count, as the
   MSX core does with its BIOS's loops. The pattern is found by bytes, so the S2 ROM works without a hard-coded
   address.
9. **Cartridge insertion resets the machine**, because the system ROM only scans for a cartridge at start-up; this
   mirrors MAME/MSX behaviour rather than pretending a hot-plugged cartridge would run.
