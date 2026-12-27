# Camputers Lynx

**Status: working.** The three models boot to BASIC, take a typed line, load TOSEC tapes through the ROM's
loader (accelerated or in real time) and draw their screens in colour; the 96K and 128K read `.ldf` disks
(the DOS's `EXT DIR` and CP/M's `EXT BOOT` work). The open items at the end are what is left.

The core is `src/cores/lynx/`: `lynx.cpp` (the machine), `keyboard.cpp` (matrix and on-screen rows), `tap.cpp`
(the `.tap` signal) and `disk.cpp` (the FD1793 wrapper and `.ldf`).

## The machines

| Model | CPU | ROM | RAM | Display | Cassette | Disk |
|---|---|---|---|---|---|---|
| Lynx 48K (1983) | Z80A 4 MHz | 16K (2 x 8K) | 48K | 256 x 248, 8 colours | yes | no |
| Lynx 96K (Sep 1983) | Z80A 4 MHz | 24K (2 x 8K + 4K or 8K) | 96K | 256 x 248 | yes | FD1793, 5.25" |
| Lynx 128K (Dec 1983) | Z80A 6 MHz | 24K (3 x 8K) | 128K | 512 x 248 | yes, twice the speed | FD1793, 5.25" |

The 48K and 96K are one design; the 128K is a different machine inside (MAME's driver header). A 192K
expansion existed and the 48K could be upgraded; only the three shipped models are offered.

## The hardware as emulated

- **The 6845.** A Motorola MC6845 (the shared `devices/video/crtc6845`, type 2). The machine clocks it at
  750 kHz on the 48K/96K (8 pixels of a 6 MHz dot clock per character) and at 1.5 MHz on the 128K (12 MHz
  dots), both giving a 64 us line: the 48K's registers are R0 = 47 (48 characters a line), R1 = 32
  (32 displayed), R4 = 77, R5 = 2, R6 = 63, R7 = 68, R9 = 3 - 314 lines; the 128K's are R0 = 95, R1 = 64,
  R4 = 70, R5 = 28, R6 = 63, R9 = 3 - 312 lines. So the fields are about 49.8 Hz and 50.1 Hz, and each
  raster is drawn whole (384 x 314 or 768 x 312) with the machine's border, the active picture a 256 x 256
  (512 x 256) window 10 characters into the line. `refresh_rate()` is 4 MHz / 80384 and 6 MHz / 119808.
- **The video planes.** A bitmap of three planes - red (bit 0 of a pixel's pen), green (bit 1) and blue
  (bit 2) - plus an alternative green bank selected by port &80 bit 4. A plane is 8K on the 48K/96K (256
  lines of 32 bytes) and 16K on the 128K (256 of 64). The ROM draws its 6 x 10 characters into the bitmap
  itself, so there is no character generator: the 6845 only walks the planes. The pen is
  `(blue << 2) | (green << 1) | red`, the eight colours of MAME's 3-bit RGB palette; a green-screen
  monitor setting turns them into green levels.
- **Banked memory.** The CPU's 64K is eight 8K pages. The banking port (&7F on the 48K/96K, &82 on the
  128K) sets which memory each page reads from (the ROMs, the user RAM, the video banks, the DOS ROM), and
  a write mask decides **which banks a write lands in at once**: a write to the video window reaches four
  copies in the video banks, so the picture is written plane by plane through different address windows.
  Reads come from the lowest bank selected (MAME's driver header and `port7f_w`/`port82_w`; followed
  exactly, including the 128K's reversed bit order and the inverter a gate in IC82 puts on two read lines).
  Writes to &4000 reach the red and green planes (and their copies), to &8000 the blue and alternate
  green.
- **The interrupt.** The 6845's VSYNC drives the Z80's /INT: one interrupt per field, latched until the CPU
  acknowledges it (the machine's /INT follows VSYNC, which lasts three lines; a latch keeps the ROM's
  handler from re-entering itself). MAME notes the machine was meant to use the 6845's CURS pin, which does
  not work, and that CP/M needs the interrupt VSYNC gives; CP/M boots here with it.
- **The keyboard.** Ten lines read at ports &80, &180 ... &980 (the high byte chooses the line), active
  low. SHIFT LOCK has no line: the machine's keyboard latches SHIFT, as this one does. BREAK (the key marked
  BREAK, the PC's Escape) is matrix line 0 bit 6; the ROM polls it, and the tape loader tests it between
  reads so a long search can be broken.
- **Sound.** A 6-bit DAC on port &84, through the shared `StereoSynth`; the same port writes the cassette
  output (bit 5) when the cassette is enabled, as MAME has it.
- **The cassette.** Port &80 bit 0 (48K) or &82 bit 2 (128K) is the input, high for a high signal; &84
  writes the output. The motor is port &80 bit 1 (48K) or bit 3 (128K); `auto_tape` follows it.
- **The disks (96K, 128K).** An FD1793 on ports &50-&53 (status, track, sector, data) and &54-&57
  (command, track, sector, data), its control latch at &58 (bits 0-1 the drive, 2 the side, 3 /MOTOR, 4
  the DOS ROM's bank), 5.25" quad-density drives. The DOS ROM sits at &E000, paged in by the latch's bit 4.
  The DOS waits for the drive's READY line (status bit 7).

## Loader acceleration

The ROM's tape routines are found by their bytes: the 48K/96K loader waits for the signal high at &0CD9 (a
32-cycle pass) and counts the high time at &0CE3 (36 cycles, in D); the 128K's outer loop at &0D7C also
reads the keyboard between polls (61 cycles) and counts the low time at &0D89 (35). While a loop's level
holds, the tape is moved on to just before the next edge, in whole passes, and the loop's counter D (and R)
step as they would have, so the loader measures the same pulse it would have in real time: the same bytes
load, in a fraction of the load's length. The test compares an accelerated and a real-time load of a TOSEC
tape byte for byte over the program's memory.

## References and licences

- MAME's `src/mame/camputers/camplynx.cpp` and `src/lib/formats/camplynx_cas.cpp`, `camplynx_dsk.cpp`
  (BSD-3-Clause, copyright-holders Robbbert and Nigel Barnes): the banking tables, the ports, the video
  plane layout, the keyboard matrix, the disk wiring and the two file formats. Ported and adapted;
  `licenses/MAME-camplynx-BSD-3-Clause.txt`, THIRD-PARTY-NOTICES.md.
- Granada's *Lynx Computing* (the machine, its BASIC, the character set), the *Camputers Lynx DOS manual*
  (XROM and the DOS commands) and PCW's March 1983 review (the keyboard's photograph and the machine's
  specification): documents, no code.
- Vitrine's own: `devices/video/crtc6845` (MC6845 type 2), `devices/cpu/z80`, `devices/storage/tape`,
  `devices/storage/floppy/controllers/wd1772` (as a WD1793), `devices/sound/dac` and `synth`.

## Firmware

Local only (`tests/data/local/firmware/lynx/`); never committed. The host's firmware manager resolves them
by id.

| Id | File | Size | SHA-1 |
|---|---|---|---|
| `lynx.lynx48_1` | lynx48k_lynx48-1.ic46 | 8K | 7ded5184561168e159a30fa8e9d3fde5e52aa91a |
| `lynx.lynx48_2` | lynx48k_lynx48-2.ic45 | 8K | c08a78ecb4eb05baa4c52488fce3648cd2688744 |
| `lynx.lynx48_1b` | lynx48k_lynx4811.ic46 (set 2) | 8K | c7b30a28d99b38dbe63a1314c78e3e614287143b |
| `lynx.lynx48_2b` | lynx48k_lynx4812.ic45 (set 2) | 8K | 259d124f05367a96f891790f9418cc9c7798e2f8 |
| `lynx.lynx96_1` | lynx96k_lynx9646.ic46 | 8K | 77a4af7557382003d697d08f364839e2dc28f063 |
| `lynx.lynx96_2` | lynx96k_lynx9645.ic45 | 8K | 3fca46bd68422d34c6cd801dd904507e52bd8846 |
| `lynx.lynx96_3` | lynx96k_lynx9644.ic44 (4K) | 4K | c372a8d26399b9b45e615b674d61ccda76491b8b |
| `lynx.lynx96_scorpion` | lynx96k_skorprom.ic44 (Scorpion v2.1) | 8K | c707bdcecef79774c2a8a23d1f3e9ba382cb9304 |
| `lynx.lynx96_danish` | lynx96k_danish96k3.ic44 | 8K | 0a57394cd986c5b338b38d514e894bace7f6e47b |
| `lynx.lynx128_1` | lynx128k_lynx128-1.ic1 | 8K | 36567c2fbd9cf72f758e8cb80c21cb4d82040752 |
| `lynx.lynx128_2` | lynx128k_lynx128-2.ic2 | 8K | e12a7ebea3fae5eb375c03e848dbb81070d9d189 |
| `lynx.lynx128_3` | lynx128k_lynx128-3.ic3 | 8K | 1092367b2af51c72ce9be367179240d692aeb131 |
| `lynx.dosrom` | lynx96k_dosrom.rom / lynx128k_dosrom.rom | 8K | e77f0ca99790551a7122945f3194516b2390fb69 |

The files' names use MAME's set names as a prefix.

## Controls

Keyboard: the machine's keys, named for their legends - `Key Break` (BREAK), `Key Control`, `Key Shift`,
`Key Shift Lock`, `Key Return`, `Key Delete`, the four arrows, `Key Space`, `Key End`, the letters, digits
and punctuation (`Key Minus` - =, `Key At` @ \, `Key Semicolon` ; +, `Key Colon` : *, `Key Comma` , <,
`Key Period` . >, `Key Slash` / ?, the brackets). `default_bindings()` binds them to the PC keyboard:
Escape for BREAK, Ctrl/Shift/Alt-free letters, CapsLock for SHIFT LOCK, Backspace for DELETE, `;` for the
`;` key and `'` for the `:` key (as MAME does), `=` for `@`, `-` for `-`.

Tape: `Play Tape`, `Stop Tape`, `RTZ Tape`, `Next Tape Block`, `Prev Tape Block`, `Record Tape`. Power:
`Reset`, `Power`.

The on-screen keyboard (`.osk.lynx`) is the machine's own rows: the number row shifted half a key right,
BREAK and DELETE at the top right, CONTROL on the left of the Q row and the up arrow left of A, SHIFT LOCK
and the down arrow at the bottom left, SHIFT beside them, the right and left arrows on the right, and
RETURN at the bottom right. White legends on the character keys, red on the control keys, the BASIC keyword
below each letter.

## Settings

Sync settings (fixed per instance): `model` (48K, 96K, 128K), `rom_set` (the 48K's two ROM pairs), `rom`
(the 96K's extension ROM: Original, Scorpion, Danish), `accelerate_loaders` (on), `auto_tape` (on).

Settings (cosmetic): `volume`, `display` (Colour, or a green-screen monitor).

## Media

- **Tape** slot: `.tap` (MAME's format - the bytes with no timing, played as 500/1000 Hz square waves at
  4 kHz on the 48K/96K and 1/2 kHz at 8 kHz on the 128K), plus WAV, CSW and TZX through the shared readers.
  `LOAD "name"` reads a BASIC file and `MLOAD "name"` a machine-code one; the ROM remembers nothing, so
  names must match exactly (no wildcards, no space between `LOAD` and the quote).
- **Disk** slots 1 and 2 (96K and 128K only): `.ldf`, the raw sectors of 10 x 512 bytes a track, 40
  single-sided or 80 double-sided cylinders. `XROM` initialises the DOS, `EXT DIR`/`EXT D.` lists a disk,
  `EXT LOAD "name"` loads a BASIC file and `EXT MLOAD "name"` a machine-code one (`EXT LOAD` refuses a
  code file with "File type"), `EXT BOOT` boots CP/M. Written disks are saved back as an `.ldf`,
  or as an extended DSK when a track has gained something the `.ldf` has no room for.

## Tests and results

`src/cores/lynx/tests/lynx_tests.cpp`, tag `[lynx]` (local tests `[lynx][local]`; they skip when the
firmware or media are absent):

| Test | Result |
|---|---|
| every model boots and draws its prompt (local) | passes |
| the frame rate is the machine's field rate | passes |
| BASIC answers a typed line on every model (`PRINT 6*7` draws 42) (local) | passes |
| a run is deterministic and a savestate halfway replays it (local) | passes |
| the state round-trips (local) | passes |
| the banking writes several banks at once and reads the lowest (local) | passes |
| a game tape loads and draws its title (3D Monster Craze by MLOAD, Air Raid by LOAD) (local) | passes |
| a 96K disk lists its directory, loads a code file (EXT MLOAD) and a 128K one boots CP/M (local) | passes |
| a frame's audio is the field's worth of samples (local) | passes |
| a tape loads through the ROM's loader, accelerated and in real time, to the same program, on the 48K and the 128K (local) | passes |
| a BASIC SAVE to a blank tape loads back on a fresh 48K machine (`SAVE"T"` / `LOAD"T"`) (local) | passes |

Also run: `[osk]` (every on-screen key is a control), `[allcores]` (the debugger on every core),
`[firmware]` (the declared SHA-1s resolve).

Checked by eye: the 48K, 96K and 128K boot screens (the LYNX logo, the 128K's "LYNX 128K 15-Dec-83", the
prompt answering `PRINT 6*7` with 42), 3D Monster Craze's title screen in red, blue and green, the Lynx
Revival disk's directory, and CP/M's green sign-on with its `A>` prompt. A GUI capture
(`vitrine --core lynx --capture ...`) with the on-screen keyboard open shows `.osk.lynx` in the machine's
rows with its red control keys and the keywords below the letters, in the TV bezel. 600 frames dump 12.05 s
of audio at 48 kHz with the boot beep.

## Open items

- **The picture is not passed through `crt_monitor`**: it is drawn as the machine's own raster (see the
  decisions). A monitor profile for the shared CRT model would be the next step if the picture's look needs
  it.
- **The 512 x 480 video expansion** is out of scope (as the brief says); the 6845 register set is read live,
  so a program that reprograms it mid-frame shows the effect, but no expansion hardware exists.
- **The printer and the UART** (COM8017 on the 48K/96K) are out of scope.
- **The 128K's `TAPE n` speeds**: the ROM sets them; the `.tap` reader fixes the tape's speed to the model
  (4000/8000 Hz). A 48K tape on a 128K at `TAPE 3` would need the speed setting; not modelled as a sync
  setting.
- **The Danish/Scorpion extension ROMs** are selectable but only smoke-tested (the machines boot).
- **Colour accuracy**: the eight pens are MAME's 3-bit RGB levels; the real monitor's phosphors and the
  RF modulator's filtering are not modelled (no composite/TV decoding option, unlike the C64 or MSX).
- **The interrupt is one per field, latched**; MAME gives the VSYNC's whole (three-line) level. A program
  that counts interrupts inside the pulse would see one here and up to three there.

## Decisions

- **The 6845's clock is the machine's, not MAME's.** MAME clocks the 6845 at 12 MHz / 8 = 1.5 MHz on both
  machines, which makes the 48K's 48-character line a 32 us line and its field 100 Hz; the 48K's field rate
  must be 50 Hz for a television, so the 48K/96K's character clock is 750 kHz. The video then reads the
  planes a character at a time from the CRTC's own counters, rather than MAME's whole-frame `update_row`.
- **The plane address is the row's start pointer plus the character's place** - the layout a real bitmap
  has (32 bytes a line). MAME's `update_row` adds the character index to `(ma << 2)`, which matches when
  `ma` is the row's start; reading `ma` live from the CRTC needs the character's place added explicitly.
- **Loader acceleration does not consume emulated time** (as MSX's does): the tape skips ahead and the
  loader's counter steps, so the load finishes in a fraction of its length. The first version advanced the
  CPU's clock as well, which made the tape advance twice on the next port read and misread bits.
- **The interrupt is latched until acknowledged**, so the ROM's handler runs once per field rather than
  re-entering itself for the whole VSYNC pulse.
- **The picture is the whole raster (384 x 314 or 768 x 312), shown 4:3**, with the active window where the
  machine puts it; the `crt_monitor` PLL model is not used because the machine's sync is stable and the
  raster already carries the border.
- **No composite-TV option**: the Lynx's colour is the monitor's RGB; a composite decode would need the
  modulator's filtering, which no source describes for this machine.
- **The 48K's RAM is 256K and the 128K's 320K internally** (as MAME's driver allocates), because the
  banking reaches beyond the fitted memory; only the fitted pages are meaningful.
