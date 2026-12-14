# Microbee

The Applied Technology and Microbee Systems Microbee range: core id `microbee`. Vitrine's own core,
built from MAME's Microbee driver (BSD-3-Clause, Robbbert) and the datasheets of the parts.

## 1. Status

Built (2026-12-14):
- Five models: **16K Standard** (`mbee`, default; Basic 5.10), **32K IC** (`mbeeic`; Basic 5.22e),
  **PC85** (`mbeepc85`; Basic 5.25, its System Menu), **56K/64K disk** (`mbee56`) and **128K**
  (`mbee128`). Each boots (local firmware); the prompted line `PRINT 6*7` answers `42` on every
  model (BASIC on the ROM models; CP/M's MBASIC/BASIC-80 on the disk models).
- Z80 at MAME's clocks (2 MHz on the 16K Standard, 3.375 MHz on the others) stepped one T-state at
  a time; the Z80 PIO (ports 00-03) for the Centronics printer output, speaker, cassette input,
  CTS and the PIO B7 link (VSYNC/Telcom clock on the early models, tied high on the 128K).
- SY6545-1 text video at 50 Hz-class raster (49.92 Hz at the BIOS's registers; 44.37 Hz when the
  16K Standard is programmed with the 108-character line of the 32K software): 64/80 columns, 16 or
  11/12-line character cells, the standard 8x16 character ROM, the programmable character RAM
  (the upper 128 characters at F800-FFFF), the alternate small font selected by R12, the colour
  RAM (fg 5-bit PROM palette, bg 3-bit + port 08 colourm), the mono palette (amber/green/white),
  the inverse-video cursor, and the full raster border rotated to the HSYNC/VSYNC origin.
- Keyboard through the 6545's light-pen scan: the CRTC's MA lines scan the 8x8 matrix (address
  bits 7-9 row, 4-6 bit), and the CPU's transparent access reads a row via R18/R19 and R31 with
  status bit 6; the old keyboard's cursor keys add the Ctrl+E/X/S/D chords (MAME's oldkb rule).
  The on-screen keyboard has the real rows and legends (`.osk.microbee`), and `default_bindings()`
  maps a PC keyboard.
- Speaker: PIO B6 through `StereoSynth` at 48 kHz (one frame is 12.019 s at 600 frames on the
  16K Standard's 49.92 Hz raster).
- Tape: Microbee `.tap` (`TAP_DGOS_MBEE`/`MBEE`, 300 and 1200 baud, the FSK waveform of MAME's
  `mbee_cas.cpp`), plus WAV/CSW through the shared tape formats; the tape deck (Play/Stop/RTZ/
  Next/Prev), the ROM's own loader, loader acceleration on by default (the edge-timing loop at
  &BD52 skipped to just before each edge with the poll count adjusted; the accelerated and
  real-time loads leave identical memory; a 300-baud program too). TOSEC's Vexed `.tap` loads and
  plays its title screen.
- `.bee`, `.com` and `.mwb` quickloads (start addresses &0900/&0100/&08C0, optional autorun as a
  snapshot-like slot); quickloads inserted at power-on wait for the BIOS to come up (as MAME's
  delay does). Cross Chase `.bee` and munch `.com` run.
- Disks on the disk models: WD2793 at ports 44-47 with intrq/drq gated at port 48, motor/side/
  density latch at 48-4F, two 3.5" drives; CPCEMU `.dsk`/`.edsk` and raw `.img`/`.ss80`/`.ds40`/
  `.ds80` images (`.img` is side-major, cylinder-major for the other raw names), Extended DSK
  write-back (or raw back in its format). 56K CP/M boots from MAME's `56k.dsk`, `DIR` lists,
  `MBASIC` computes `PRINT 6*7`, `SAVE 1 TEST` writes back a changed DSK. The 128K boots the TOSEC
  128K CP/M `.img`, whose `BASIC` answers `PRINT 6*7`, and MAME's 128K system shell.
- Savestates (`microbee` v1) with the CPU, PIO, CRTC, FDC, drives, RTC, synth, RAM, video/colour/
  PCG RAM, bank pages, media queues and tape deck; a halfway state replays to the same digest.
- Debug services: MemoryDomains (RAM, System Bus, VRAM, PCG RAM, Colour RAM, BASIC ROM),
  Debuggable, Disassembler, Tracer, ExecHooks (exec/step/port-write/RAM-access).
- Launcher: maker "Applied Technology"; description names the models, Microbee and Microbee
  Systems. A TV bezel is chosen as the period monitor/TV.

Open items are in §10.

## 2. The machines

| Model id | Name | ROM | Clock | RAM | Video colour | Disk | Notes |
|---|---|---|---|---|---|---|---|
| `mbee` | 16K Standard | Basic 5.10 (4 x 4K) | 2 MHz (12 MHz / 6) | 32K at 0-7FFF | no (mono amber by default) | no | CRTC 12 MHz / 8 = 1.5 MHz; 96-character BIOS line, 313 lines, 49.92 Hz |
| `mbeeic` | 32K IC | Basic 5.22e (2 x 8K) | 3.375 MHz (13.5/4) | 32K at 0-7FFF | yes | no | CRTC 13.5/8 = 1.6875 MHz; 108-character line, 49.92 Hz; NET/PAK ROMs |
| `mbeepc85` | PC85 | Basic 5.25 (2 x 8K) | 3.375 MHz | 32K at 0-7FFF | yes | no | System Menu; 8K Telcom, Wordbee/Help/Shell PAK ROMs |
| `mbee56` | 56K/64K disk | 56kb.rom (4K at E000) | 3.375 MHz | 56K at 0-DFFF | yes | WD2793 | BIOS boots CP/M from drive A |
| `mbee128` | 128K | bn54.bin (8K) | 3.375 MHz | 128K, 16 x 4K pages | yes | WD2793 | U39 PAL banking; MC146818 at 04/06/07 |

Left open: 256TC, Teleterm, Premium PC85, 128K Premium, Premium Plus and the Swedish ROMs (§10).

## 3. Hardware as emulated

- **Memory maps**: mbee/mbeeic/pc85: 32K RAM, 16K BASIC at 8000-BFFF, PAK at C000-DFFF (16 8K
  slots of pakdef, or external), NET at E000-EFFF (4K window; the 8K PC85 Telcom switches halves
  on port 0A bank bit), VRAM/PCG/colour at F000-FFFF. mbee56: 56K RAM, 4K DOS ROM E000-EFFF.
  mbee128: sixteen 4K pages through the U39 PAL (read/write per page, ROM/RAM/video, S5 bit,
  extra RAM bits), as MAME's `setup_banks`.
- **Ports**: PIO 00-03, port 08 video control (`0x4E` mask; bit 6 colour RAM, bits 1-3 colourm),
  port 0A PAK/Telcom bank, port 0B (bit 0 stops the keyboard scan and selects PCG at F000),
  CRTC 0C/0D (SY6545 index/data), port 1C on the 128K (masked to 30), FDC 44-47 and 48-4F,
  port 50-57 bank register on the 128K, RTC 04/06/07 on the 128K.
- **Video**: the SY6545-1 engine (extended `Crtc6845` Type::Sy6545; light-pen latch R16/R17,
  update address R18/R19, status bit 6 LPEN/bit 5 VSYNC, R31 as the transparent-access trigger).
  Each CRTC character is drawn from the live MA/RA/DISPTMG/CUDISP state into a raster buffer
  rotated so the raster starts at the HSYNC column and the VSYNC line; the border is black. The
  frame length follows the current CRTC registers (chars/line x lines/frame, CPU cycles 4/3 on
  the 2 MHz model and 2 on the others), so a game that changes to 80 columns x 11-line cells gets
  its full raster. The virtual display aspect is 4:3.
- **Keyboard**: 8 x 8 matrix scanned by the CRTC's MA lines; a pressed key asserts the 6545 light
  pen (status bit 6). Transparent access writes R18/R19 and R31, the core checks the matrix at the
  update address and asserts the light pen latch. Old keyboards map cursor keys to Ctrl+E/X/S/D
  (MAME's oldkb rule).
- **Sound**: PIO B6 speaker bit through `StereoSynth`; no other sound chip on these models.
- **Printer**: PIO A to a byte buffer (the `emu::Printer` service when the printer setting is on).
- **Tape**: `.tap` parsed into one TapeBlock per program (leader/header at 300 baud, program at
  the speed byte's rate; 2400 Hz = 1, 1200 Hz = 0; start + 8 LSB + 2 stop bits). WAV/CSW are the
  shared readers. The deck scales 3.5 MHz tape T-states to the CPU clock. Loader acceleration
  detects the ROM's edge-timer loop (`INC B; IN A,(02); XOR C; AND 01; JP Z`) in any model's ROM,
  advances the deck to just before the next edge and adds the skipped poll count to B; an edge
  already passed suppresses the skip. The four read-address bytes/force-interrupt status type
  quirk of the Microbee BIOS is a `Wd1793` option (`set_read_address_four_bytes`), leaving other
  users' behaviour unchanged.
- **Disks**: `Wd1793` drives at 2 MHz FDC clock (step rates use the shared chip's model; data
  transfers on demand); CPCEMU DSK/EDSK via `flux_from_cpc_dsk`, raw sector images via
  `flux_from_raw_sectors` with 10 x 512-byte sectors, gap 3 = 23. Drive sounds kind "3.5inch".
- **RTC**: shared `Mc146818` ticks in emulated microseconds on the 128K; the interrupt line is
  not wired to PIO B7 (the default PIO B7 is tied high; setting PIO B7=RTC reads low, see §10).
- **Reset**: on power-on RAM is cleared to 00 (a fixed pattern), PCG RAM reloads the character
  ROM, banks reset, CRTC hard-reset; the Reset control resets the CPU/PIO/CRTC counters and PC as
  MAME's machine reset does (the 56K starts at E000, the others at 8000).

## 4. References and licences

- MAME's Microbee driver (`tools/newcores/ref/microbee/mame/mbee.cpp`, `mbee.h`, `mbee_m.cpp`,
  `mbee_v.cpp`, `src/lib/formats/mbee_cas.cpp`), BSD-3-Clause, copyright-holder Robbbert. The
  ROM scan/decode routines and MAME's old-kb matrix and palette/port behaviour were read as the
  reference; `microbee.cpp`, `microbee_tape.cpp` and `keyboard.*` carry the BSD notice and the
  `Derived from:` line, with `licenses/MAME-microbee-BSD-3-Clause.txt` and a row in
  `THIRD-PARTY-NOTICES.md`.
- Zilog Z80 PIO, WD2793 and Synertek SY6545-1 datasheets; the Microbee ROMs' own code (keyboard
  timing, tape FSK edge timer/threshold, header and block CRC `c = c - byte - 1`).
- Shared devices used: `devices/cpu/z80`, `devices/io/z80pio`, `devices/video/crtc6845` (extended
  with `Type::Sy6545`), `devices/storage/floppy/controllers/wd1793` (extended with the Microbee's
  Read Address four-byte option and Force Interrupt status-type preservation),
  `devices/storage/floppy/*`, `devices/storage/tape/*`, `devices/rtc/mc146818`,
  `devices/sound/synth`, all Vitrine's own except where their READMEs say.

## 5. Firmware

File names are in `tests/data/local/firmware/microbee/` (MAME set-prefixed); the core declares the
SHA-1s and the host resolves by size and hash.

| Firmware id | File | Size | SHA-1 | Models |
|---|---|---|---|---|
| `microbee.bas510a` | bas510a.ic25 (Basic 5.10) | 4096 | `f36fd0afb3f1df26edc67919e78000b762b6cbcb` | mbee |
| `microbee.bas510b` | bas510b.ic27 | 4096 | `dcbdd9df78b4b6b2972de2e4050dabb8ae9c3f5a` | mbee |
| `microbee.bas510c` | bas510c.ic28 | 4096 | `9b46458e5755e2c16cdb191a6a70df6de9fe0271` | mbee |
| `microbee.bas510d` | bas510d.ic30 | 4096 | `c0fea9fd0e25beb9faa7424db8efd07cf8d26c1b` | mbee |
| `microbee.charrom.ic13` | charrom.ic13 (2K, duplicated) | 2048 | `a3cd4f5d0d3c71137cd1f0f650db83333a2e3597` | mbee |
| `microbee.prom.ic16` | 82s123.ic16 (fg PROM) | 32 | `0454051697b23e4561744466fb31e7a133d02246` | mbee |
| `microbee.bas522.low` | bas522e.ic5 / bas522d.ic5 | 8192 | `a158f7803296766160e1f258dfc46134735a9477` | mbeeic |
| `microbee.bas522e.high` | bas522e.ic10 (522d accepted) | 8192 | `332844433763331e9483409cd7da3f90ac58259d` | mbeeic |
| `microbee.telcom10` | telcom10.mbn | 4096 | `c73dc4dcf4c69419842fa4b52aa92e86924a2e2b` | mbeeic |
| `microbee.wbee12` | wbee12.mbp | 8192 | `33b3995988fc51ddef1568e160dfe699867adbd5` | mbeeic |
| `microbee.help1` | help1.mbp | 8192 | `5ed30636f48e9d208ce2da367ba4425782a5bce3` | mbeeic |
| `microbee.bas525a` | bas525a.rom | 8192 | `0495308c7e1d84b5989a3af6d3b881f4580b2641` | mbeepc85 |
| `microbee.bas525b` | bas525b.rom | 8192 | `dd288f3e6737627f50d3d2a49df3e57c423d3118` | mbeepc85 |
| `microbee.telcom321a` | telcom321a.mbn | 8192 | `c45b8d03629e86231c6b256a7435abd87d8872a4` | mbeepc85 |
| `microbee.wbee13r3` | wbee13r3.mbp | 8192 | `5af1b8d21a0f21534ed1833ae919dbbc6ca973e2` | mbeepc85 |
| `microbee.help2` | help2.mbp | 8192 | `1456abc6ed0501a3b15a99b4302750843293ae5f` | mbeepc85 |
| `microbee.shell` | shell.mbp | 8192 | `8edc086710cb558f2146d660eddc8a18ba6a141c` | mbeepc85 |
| `microbee.charrom` | charrom.bin (4K, normal+small) | 4096 | `e57ac94e03638075dde68a0a8c834a4f84ba47b0` | mbeeic, mbeepc85, mbee56, mbee128 |
| `microbee.prom.ic7` | 82s123.ic7 (fg PROM) | 32 | `0ee72377831c21339360c376f7248861d476dc20` | mbeeic, mbeepc85, mbee56, mbee128 |
| `microbee.56kb` | 56kb.rom | 4096 | `b6056339402a6b2677b0e6c57bd9b78a62d20e4f` | mbee56 |
| `microbee.bn54` | bn54.bin | 8192 | `46e1a5cfd5795b8cf528bacf9dc79398ff7d64af` | mbee128 |
| `microbee.silver` | silver.u39 (BAD_DUMP PAL) | 16384 | `781fe648488dec90185760f8e081e488b73b68bf` | mbee128 |

The 522d high ROM is an Acceptable alternative (`a5383067bc712123849710d8b69cbd879d17a61f`).
Only the default model's files are marked required in the manifest; the others are optional but
resolved by id when present. All hashes were computed with `sha1sum` and agree with MAME's
`ROM_START` blocks.

## 6. Controls

Keyboard controls are `Key A`..`Key Z`, `Key 0`..`Key 9`, `Key At`, `Key Left Bracket`,
`Key Backslash`, `Key Right Bracket`, `Key Caret`, `Key Delete`, `Key Colon`, `Key Semicolon`,
`Key Comma`, `Key Minus`, `Key Period`, `Key Slash`, `Key Escape`, `Key Backspace`, `Key Tab`,
`Key Linefeed`, `Key Return`, `Key Lock`, `Key Break`, `Key Space`, `Key Up`, `Key Down`,
`Key Left`, `Key Right`, `Key Ctrl`, `Key Shift`; tape `Play Tape`, `Stop Tape`, `RTZ Tape`,
`Next Tape Block`, `Prev Tape Block`; `Reset` and `Power`. The on-screen keyboard is in the
machine's rows (number row, QWERTY, ASDF, ZXCV, space/cursor row) with double legends.

## 7. Settings

- Sync: `model` (mbee default, mbeeic, mbeepc85, mbee56, mbee128); `pio_b7` (VS, RTC, Tied high,
  Reserved; per-model default VS, Tied high on mbee128); `accelerate_loaders` (default true);
  `quickload_autorun` (default true); `printer` (default false).
- Cosmetic: `monitor` (Auto/Colour/Green/Amber/White; Auto is colour on a colour model and amber
  on the 16K Standard, as MAME's monochrome switch defaults), `speaker_volume` (0-100).

## 8. Media

- `tape`: `.tap`, `.wav`, `.csw` (queue). `.tap` is the Microbee TAP (header SOH 1, name, type,
  length/block count, load and execute addresses, speed byte, auto-start, unassigned, CRC).
- `disk1` / `disk2` (disk models): `.dsk`, `.edsk`, `.img`, `.ss80`, `.ds40`, `.ds80`.
  `.img` is side-major (TOSEC CP/M image); `.ss80`/`.ds40`/`.ds80` are cylinder-major.
- `quickload` (non-disk models, snapshot-like): `.bee` (to 0900), `.com` (to 0100), `.mwb` (to
  08C0), and a `.bin` quickload is not yet decoded (open item).
- Written disks return as Extended DSK for `.dsk` or raw sectors in the same layout; the `SAVE`
  test writes a changed DSK back through `MediaBay::written`.

## 9. Tests and results

`src/cores/microbee/tests/microbee_tests.cpp`, tag `[microbee]` (local tests also `[local]`):
all 12 test cases pass (14975 assertions at the last run). They cover: every model boots to its
prompt; `PRINT 6*7` answers 42 on mbee, mbeeic, mbeepc85, mbee56 (MBASIC) and mbee128 (TOSEC
128K CP/M BASIC); 56K CP/M DIR/MBASIC/SAVE write-back; Vexed `.tap` load and title; synthetic
loader acceleration equals real time (55 vs 188 frames) and a 300-baud program; `.tap` parser;
`.bee`/`.com` quickloads; WAV and CSW acceptance; 600-frame audio length (576921 samples =
12.019 s); determinism and savestate replay; debug services. Shared device tests `[wd1793]`,
`[z80pio]`, `[crtc6845]`, `[allcores]` and `[osk]` pass. `vitrine-cli run --core microbee
--frames 600` with `--dump` gives 768x313 PNG frames and a 12.019 s WAV; the pictures of all five
models and of Vexed, Cross Chase, munch and the 56K/128K CP/M prompts were looked at. The
`[allcores]` debugger and OSK checks pass. The launcher lists `microbee` with maker "Applied
Technology".

## 10. Open items

- Models: 256TC, Teleterm, Premium PC85, 128K Premium, Premium Plus and the Swedish variants
  (also the 256TC's new keyboard/scan CPU), premium video (attribute RAM inverse/flash, PCG
  banks), and the 16K Standard's small-font/40-column modes where the 2K character ROM has no
  small set.
- External cartridge/PAK/NET sockets (`.mbp`/`.mbn` software-list files); built-in PAK/NET ROMs
  are emulated.
- `.bin` quickload decoding (`z80bin`), and tape recording/write-back (the deck supports record
  but the Microbee's `SAVE` path is not wired/tested).
- The 128K's MC146818 interrupt line to PIO B7 and the PIO B7=RTC setting (reads low for now);
  the 56K/64K and 128K disk monitors' diagnostics; `mbee128` PAL is the BAD_DUMP silver.u39 as
  MAME uses.
- Printer handshake fidelity (bytes are collected on PIO A/ARDY; the older serial printer is not
  emulated).
- Disk step-rate timing uses the shared WD1793's 1 MHz-derived rates on a 2 MHz FDC clock (data
  and search timing are real-time); `.ds40`/`.ds80` side order is an assumption (`.img` is
  side-major).
- Keyboard physical row layout was reconstructed from MAME's matrix legends (no manual photo in
  the local data); a photograph should confirm the top-row legends.

## 11. Decisions

- **Frame length follows the CRTC registers** (chars/line x lines/frame times the CPU/CRTC ratio)
  rather than a fixed nominal cycle count. This keeps the raster aligned when software (Cross
  Chase, Sting...) switches to 80 columns x 11 scanlines; the BIOS's default is 49.92 Hz on all
  models (the 16K Standard's 96-character line gives the same rate as the 32K's 108-character
  line), and 16K software selecting 108 characters runs at 44.37 Hz as the real clock division
  gives. The `VideoView` virtual aspect is 4:3 for the full raster including the border.
- **`pio_b7` and monitor** split as MAME's CONFIG/monitor switches: the former is sync (affects
  the Telcom clock), the latter cosmetic.
- **The `.tap` program speed is header byte 14** (as the ROM reads `00FE`); byte 15 is
  auto-start. MAME's `mbee_cas.cpp` reads `+15`; both local TAPs have both bytes nonzero. Our
  synthetic tests set byte 14.
- **Loader acceleration is a ROM-pattern hook** in `ExecHooks`-free machine code (`OnExecFetch`):
  the edge-timer loop is recognised by its bytes in any model's ROM, keeping the loader exact.
- **Quickloads defer until frame 120** when inserted at power-on, as MAME's quickload delay lets
  the BIOS boot; inserted after boot they apply at once.
- **Shared device extensions**: `Crtc6845` gains `Type::Sy6545` with direct register/status
  access and light-pen/update-address helpers; `Wd1793` gains an opt-in four-byte Read Address and
  preserves the status type across Force Interrupt (defaults unchanged; its tests and other cores
  still pass).
- **Raw disk images**: `.img` 400K is 40-track double-sided side-major (TOSEC 128K CP/M);
  `.ss80`/`.ds40`/`.ds80` are cylinder-major; `.dsk`/`.edsk` use the shared CPCEMU parser.
- **Audio** uses `StereoSynth` on the CPU clock with a speaker level of 60 per volume unit
  (default 75), matching the beeper cores.
