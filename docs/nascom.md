<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Nascom

**Status.** The `nascom` core boots the **Nascom 1** and **Nascom 2** to their
monitors, types on their keyboards, runs BASIC on the Nascom 2
(`PRINT 6*7` gives `42`) and the Nascom 1 monitor's arithmetic
(`A 15 15` gives `002A` = 42), loads TOSEC `.cas` tapes through the monitor's
`R` command and runs real software (Breakout's title screen), loads `.nas`
snapshots, plays WAV/CSW tapes with loader acceleration, records monitor `W`
and BASIC `CSAVE` output as CSW and round-trips both back through the ROM,
and provides the `.osk.nascom` keyboard, the CRT picture with border,
savestates, deterministic runs and the debug services. Since 29 December 2026 it has
**disk drives** (Lucas Logic's floppy card) with NAS-DOS in ROM, the **Nascom 2 with CP/M**, the
**Advanced Video Card** with its colours and 80 columns, and the ROMs that went into the board's
spare sockets. The network card and TOSEC `.tap`/MAME `.chr` files are open items.

## The machines

| `model` | CPU | Monitor ROMs (`monitor` setting) | Display | RAM |
|---|---|---|---|---|
| `Nascom 2` (default) | Z80 at 4 MHz with one wait state per memory access | Nas-Sys 3 (default), Nas-Sys 1, Nas-Sys 3 (AVC), Nas-Sys 3 (NET) | 48 x 16, 8 x 14 character cell, NASGRA graphics ROM | 1K video + 1K work + expansion RAM (`ram` 8K/16K/32K/48K, default 48K) |
| `Nascom 2 CP/M` | as the Nascom 2 | CP/M 3.2 (default), CP/M 2.1 | as the Nascom 2 | 60K from &0000, the ROM at &F000, 1K video at &F800 and 1K work at &FC00 |
| `Nascom 1` | Z80 at 2 MHz | NasBug T4 (default), NasBug T1, NasBug T2, B-Bug | 48 x 16, 8 x 16 character cell | 1K video + 1K work + expansion RAM (`ram` 8K/16K/32K/48K, default 48K) |

The Nascom 2 maps its 8K BASIC ROM at `&E000-&FFFF` (NASCOM ROM BASIC
Ver 4.7); the Nascom 1 has no BASIC ROM. The Nas-Sys 3 (NET) ROM starts by
jumping to `&D000` on the network card and is not usable without that card
(open item).

## Hardware as emulated

- **CPU and bus:** Vitrine's T-state Z80. The Nascom 1 runs at 2 MHz
  (`16 MHz / 8`); the Nascom 2 at 4 MHz (`16 MHz / 4`) with one wait state on
  every memory access, as MAME's clocks and the machine's slow memory give it.
  Memory map: monitor ROM `&0000-&07FF` (1K NasBug T1/T2 ROMs read `&FF` in
  the upper half), 1K video RAM `&0800-&0BFF`, 1K work RAM `&0C00-&0FFF`,
  expansion RAM from `&1000` up to the selected size, and on the Nascom 2 the
  8K BASIC ROM at `&E000-&FFFF`. Unmapped reads return `&FF`; writes to ROM
  are ignored. Power-on clears RAM, video RAM and the CPU.
- **Display:** a 48 x 16 monochrome character display. The top line lives at
  video RAM offset `&3CA` and the following 15 lines at `&00A + line * 64`,
  as the hardware scans it. The character generator is MAME's 8 x 16 layout
  for the Nascom 1 (128 characters, 2K ROM) and 8 x 14 for the Nascom 2
  (256 characters: the same 127-character ROM plus the 2K NASGRA graphics
  ROM). A scanline is rendered from the character RAM as the raster runs and
  fed a pixel at a time to `devices::CrtMonitor` with a PAL-like TV profile:
  648 dots a line at 10.125 MHz, 312 lines at 50.08 Hz, a 40-dot line sync
  and 384 x 224 (Nascom 2) or 384 x 256 (Nascom 1) characters centred inside
  a 4:3 raster, so the picture has the machine's blank border. There is no
  sound hardware: the core outputs silence through `devices::StereoSynth` at
  48 kHz.
- **Keyboard:** the 8 x 7 matrix, scanned by port 0: a falling edge of bit 0
  advances the row-select counter, a falling edge of bit 1 resets it, and a
  read of port 0 returns the selected row's seven contacts active low with
  bit 7 high. The physical layout is the machine's printed arrangement, with
  Nascom 2's CTRL, `[` and `]` keys, a wide SPACE and SHIFT, and the cursor
  keys. Controls are named `Key A`, `Key Return`-style with the machine's
  legends (`Key New Line`/`Enter Escape` represented as `Key Enter`, etc.);
  `default_bindings()` maps the PC keyboard.
- **UART and cassette:** a 6402-style AY-3-1015/HD-6402, eight data bits, no
  parity, one stop bit, 16x clocks. Port 1 is the data register; port 2 is the
  status byte (bits 0, 4, 5 high; bit 1 overrun, bit 2 parity, bit 3 framing,
  bit 6 TBMT, bit 7 DAV), as in MAME. Port 0 bit 4 is the cassette motor.
  The Nascom 1's UART clock is 3906.25 Hz (244 baud), its "1" a 1953.125 Hz
  square wave and its "0" a steady high level. The Nascom 2 uses Kansas City
  FSK, 2400 Hz for a one and 1200 Hz for a zero, at 300 or 1200 baud (`baud`
  sync setting); the 40 kHz input sampler decodes the tones back to the
  UART's serial input.
- **Tape media:** `.cas` is TOSEC's logical cassette image, records of
  `FF FF FF FF`, a five-byte header (address low/high, length where 0 is 256,
  descending block number, header checksum), up to 256 data bytes and their
  sum; the file's leading name/comment area and trailing auto-run command are
  ignored. Each record is sent as the monitor's serial stream (the four sync
  bytes, header, data, data checksum) in the selected modulation. WAV and CSW
  are read through the shared tape formats. The `.cas` record reader accepts
  the TOSEC variants including the trailing `.` line of `.nas` files; the two
  malformed TOSEC `.cas` files with no valid record are refused with a clear
  message.
- **Snapshots:** `.nas` is MAME's (and TOSEC's `[NAS]`) textual memory image:
  each line is a hex address and up to eight hex bytes, with an optional
  checksum; the bytes are written through the memory map (RAM only). The
  snapshot slot is non-queued and applied when inserted.
- **Loader acceleration:** when on (the default), while the monitor waits for
  a UART byte the cassette clocks are run ahead to the next decoded byte.
  Every bit is still decoded from the waveform, only the CPU's polling time is
  skipped; switching acceleration off loads in real time and gives the same
  memory (tested).
- **Recording:** `Record Tape` puts the deck in record mode; the monitor's `W`
  and BASIC's `CSAVE` produce a CSW signal from the UART transmitter; press
  `Stop Tape` to finish the recording (as the other cores' decks do).
  `MediaBay::written()` returns the recorded tape as a `.csw`; the
  monitor's `R`, BASIC's `CLOAD` and the WAV/CSW readers play it back.
- **Disk drives** (`disks`, and always on `Nascom 2 CP/M`; `src/cores/nascom/disks.cpp`): Lucas Logic's floppy card, an
  FD1793 at ports &E0 to &E3, a latch at &E4 (drives in bits 0 to 3, side in bit 4, motor in bit 5, density in bit 6) and
  the controller's signals at &E5. Up to four 5.25-inch drives of 77 or 80 tracks. The motors stop ten seconds after
  the last selection. Reading &E4 tells CP/M whether the drives have one head or two, which a user set with links;
  here the answer suits the disks that are in, as CP/M reads a one-sided disk only when it is told so.
- **NAS-DOS** (`rom_d000`): a disk system in ROM at &D000, started with `ED000`. `]D` lists the disk, `]E:NAME` runs a
  file and `]U` starts whatever the disk's first sector holds. Each side is a disk of its own
  (`src/devices/storage/floppy/formats/nas_dos`).
- **Advanced Video Card** (`video_card`; `src/cores/nascom/video_card.cpp`): Lucas Logic's model B, from its hardware
  manual 2.1 and MAME. A 6845 at &B0 and &B1 and a latch at &B2; three planes of 16K, for red, green and blue, that lie
  over &8000 to &BFFF while the latch selects them (several are written at once). 392 dots across in eight colours, or
  784 in four, over 256 lines; the CP/M disks' `AVCTXT` makes 80 columns of it. The latch also passes the Nascom's own
  picture through, and that is what is shown after a reset. The frame rate follows the picture that is shown.
- **Sockets on the board:** `rom_d000` (NAS-DOS or the ZEAP 2.1 assembler), `rom_c000` (Debug and Nas-Dis) and `rom_b000`
  (Naspen, NAS-Print 80 or Sys-Ex).
- **Debug services:** `MemoryDomains` (`RAM`, `System Bus`, `Video RAM`,
  `Monitor ROM`, `Character ROM`, `BASIC ROM`), `Debuggable`, `Disassembler`,
  `Tracer`, `ExecHooks` (exec, step, port-write, and RAM-access hooks for data
  reads/writes only), plus `MediaBay`, `TapeDeckStatus`, `DriveLight`,
  `OnScreenKeyboard`.
- **Savestates:** versioned `nascom` section holding counters, machine
  timing, tape/decoder clocks, RAM and video RAM, UART and PIO state, media
  queues, tape deck, CPU, synth and monitor state.

## References and licences

- **MAME** `src/mame/nascom/nascom1.cpp`, `license:GPL-2.0-or-later`,
  `copyright-holders:Dirk Best, Paul Danials`: the memory map, ports,
  keyboard matrix, UART/status wiring, cassette modulation, character
  layouts, BIOS ROM identities and reset address. Ported in
  `src/cores/nascom/*`; see `THIRD-PARTY-NOTICES.md` and
  `licenses/MAME-nascom-GPL-2.0-or-later.txt`. `src/devices/bus/nasbus/floppy.cpp`, `avc.cpp` and
  `src/lib/formats/nascom_dsk.cpp` (Dirk Best, the same licence) are where the disk controller and the video card come from.
- The Advanced Video Card's hardware, software and quick reference manuals, from the 80-BUS archive (local copies in
  `tests/data/local/nascom/docs`).
- The TOSEC `.cas`/`.nas` formats were determined from the local TOSEC sets
  and MAME's `nascom_snap` software lists.
- The machine's own keys, monitor commands and displays were checked by
  running the local monitor and BASIC ROMs.

## Firmware

Drop the local dumps (matching by SHA-1, name is only a guide) in the
firmware directory. All files are local-only (not committed).

| Firmware id | File / part | Size | SHA-1 | Source |
|---|---|---:|---|---|
| `nascom.chars` | `nascom1_nascom1.ic16` / `nascom2_nascom1.ic66` (MCM6576P character generator) | 2048 | `be6e1cc80e7f95a032759f7df19a43c27ff93a52` | MAME nascom1/nascom2 |
| `nascom.graphics` | `nascom2_nasgra.ic54` (NASGRA graphics ROM) | 2048 | `d384297e9b02cbcb283c020da51b3032ff62b1ae` | MAME nascom2 |
| `nascom.basic` | `nascom2_basic.ic43` (8K BASIC) | 8192 | `c41669c2b6d6dea808741a2738426d97bccc9b07` | MAME nascom2 |
| `nascom.nassys3` | `nascom2_nassys3.ic34` (Nas-Sys 3, default) | 2048 | `d55dccec2d1da992a39c38b0b6d24e3809073513` | MAME nascom2 |
| `nascom.nassys1` | `nascom2_nassys1.ic34` (Nas-Sys 1) | 2048 | `29da7d462ba3f569f70ed3ecd93b981f81c7adfa` | MAME nascom2 |
| `nascom.nassys3a` | `nascom2_nassys3a.ic34` (Nas-Sys 3 AVC) | 2048 | `7bfb574c1f8ce0f460a53b9a6c11c711aabccbb8` | MAME nascom2 |
| `nascom.nassys3n` | `nascom2_nassys3n.ic34` (Nas-Sys 3 NET) | 2048 | `dab81511925be36044b3e8b0ba26a0c717fe83ae` | MAME nascom2 |
| `nascom.nasbugt4` | `nascom1_nasbugt4.rom` (NasBug T4, default) | 2048 | `00218652927afc6360c57e77d6a4fd32d4e34566` | MAME nascom1 |
| `nascom.nasbugt1` | `nascom1_nasbugt1.ic38` (NasBug T1) | 1024 | `3f9a8632826003d6ea59d2418674d0fb09b83a4c` | MAME nascom1 |
| `nascom.nasbugt2` | `nascom1_nasbugt2.ic38` (NasBug T2) | 1024 | `485b20a560b587cf9bb4208ba203b12b3841689b` | MAME nascom1 |
| `nascom.bbug` | `nascom1_bbug.rom` (B-Bug) | 2048 | `99ce4d771871b3d797cc465d6245c40e41acef3e` | MAME nascom1 |
| `nascom.cpm32` | `cpmbt32` (CP/M boot ROM 3.2) | 2048 | `d0958c231e5b121b6c4c97d03c76c207acf90f5a` | MAME |
| `nascom.cpm21` | `cpmbt21` (CP/M boot ROM 2.1) | 2048 | `60c8335f24798f8de7ad48a4cd03e56a60d87b63` | MAME |
| `nascom.nasdos` | `nasdos.rom` (NAS-DOS) | 4096 | `1d063d04be5024f128bd589e6edc066e9a63fc1b` | MAME |
| `nascom.zeap` | `zeap21.rom` (ZEAP 2.1) | 4096 | `e6dff4c30eecc9a5557395088d1d83776b9b4514` | MAME |
| `nascom.nasdis` | `odebdis.rom` (Debug and Nas-Dis) | 4096 | `545466ab12bcf2ab613d6aff90946efa319bd943` | MAME |
| `nascom.naspen` | `naspen.rom` (Naspen) | 2048 | `6e69b3eb679f1b6c7363aa1b751f3b17aac284b1` | MAME |
| `nascom.nasprint` | `nasprint.rom` (NAS-Print 80) | 2048 | `9d4a912d7b4fda49690cb44ea317983cf12d6974` | MAME |
| `nascom.sysex` | `sysex.rom` (Sys-Ex) | 2048 | `3e8b9dcd1f42db00a11f68cde2fbc43aa3498646` | MAME |

## Controls and settings

Controls: `Key A`..`Key Z`, `Key 0`..`Key 9`, the punctuation keys, `Key
Space`, `Key Shift`, `Key Ctrl` (Nascom 2), `Key Backspace`, `Key Enter`,
cursor keys, `Reset`, `Power`, and the tape transport (`Play Tape`, `Stop
Tape`, `RTZ Tape`, `Next Tape Block`, `Prev Tape Block`, `Record Tape`).

| Sync setting | Values / default | Meaning |
|---|---|---|
| `model` | `Nascom 2` (default), `Nascom 2 CP/M`, `Nascom 1` | machine and CPU clock |
| `monitor` | Nas-Sys 3 (default), Nas-Sys 1, Nas-Sys 3 (AVC), Nas-Sys 3 (NET), NasBug T4, NasBug T1, NasBug T2, B-Bug; CP/M 3.2 or 2.1 on the CP/M model | monitor ROM version |
| `ram` | 8, 16, 32, 48 (default 48) KiB | expansion RAM above the 1K video and 1K work RAM |
| `disks` | `false` (default) | the floppy card and its drives, on the Nascom 2 |
| `video_card` | `false` (default) | the Advanced Video Card |
| `rom_d000`, `rom_c000`, `rom_b000` | empty (default) | the ROMs in the sockets |
| `baud` | `300` (default), `1200` | Nascom 2 cassette baud switch |
| `accelerate` | `true` (default) | loader acceleration |
| `auto_tape` | `true` (default) | deck follows port 0 bit 4's motor line |

There are no cosmetic settings (`put_settings()` is empty); the launcher uses
the period black-and-white TV bezel, or a colour monitor's with the Advanced Video Card. The preset
`nascom2-nasdos` has the drives, NAS-DOS and the card.

## Media

- Slot `tape` (id `tape`): `.cas`, `.wav`, `.csw`. The slot queue is
  preserved in savestates; `written()` returns a recorded `.csw`, and
  `blank_tape()` is an empty CSW.
- Slot `snapshot` (id `snapshot`, non-queued): `.nas`.
- Slots `disk1` to `disk4`: `.dsk` and `.img` of sectors (NAS-DOS: 327,680 or 655,360 bytes; CP/M: 394,240 or 788,480),
  `.td0`, `.imd`, and dumps of tracks (HFE, SCP and the like). What is written is kept in the image.
- **Starting by itself:** a NAS-DOS disk is told `ED000` and then `]U` if its first sector is a program, `]E:RUN ME` if it
  has that file, or `]D`. A CP/M system disk is started by the ROM; a CP/M disk without a system goes in the second drive,
  with a system disk in the first.

## Tests and results

`./build/win-msvc-debug/tests/vitrine_tests.exe "[nascom]"` passes all 13
test cases (2455 assertions): every model/monitor boot, typed lines on both
models, the keyboard layout, the border and 4:3 aspect, RAM options/ROM map,
determinism and savestate round-trip, silence length, monitor `R` loading
Breakout and running its title screen, Nascom 1 `R`, accelerated vs
real-time loads, `.nas` snapshot loading, monitor `W`/`R` recording
round-trip, and BASIC `CSAVE`/`CLOAD` round-trip. `[allcores]` and `[osk]`
also pass. The CLI dump of 600 frames has a 11.98 s WAV (50.08 Hz) and a
484-pixel-wide 4:3 picture with the black border around the 48-column text.

## Open items

- **Disks:** Gemini's controllers and the other makers' (Henelec, the G805) are not made, nor are their disks read.
- **Nas-Sys 3 (NET)** needs the NASBUS network card at `&D000`; the ROM is
  selectable but does not boot without that hardware.
- **TOSEC `.tap` files** are not read. Looked at (2026-12-15): Hangman's `.tap` is one ZX Spectrum-style TAP
  block (a 16-bit length, 2721 = the file less two; flag `FF`; data; checksum) holding a Nascom BASIC program as it
  sits in memory from BASIC's program start &10FA (a zero, then the first line's link &1118, line 10, `REM`), so it
  needs loading into BASIC's program area with BASIC's pointers set, not the monitor's records. The two ROM BASIC
  `.tap` files are real ZX Spectrum tapes (a "Loader" header block and a Spectrum BASIC loader), not Nascom media.
  **`.chr` character-ROM snapshots**
  (MAME's second snapshot interface) are not implemented.

## Decisions

- Video geometry is chosen so the 48 x 16 text area sits inside a normally
  overscanned 4:3 PAL raster (648 dots/line at 10.125 MHz, 312 lines,
  50.08 Hz), giving the border while keeping the CPU's cycles per scanline
  whole (256 on the Nascom 2, 128 on the Nascom 1). MAME's driver uses a
  tight 384-pixel screen with no border.
- The Nascom 2's wait state is modelled as one extra T-state on every memory
  access (opcode fetch, data read and write), the reading of the brief's
  "2 or 4 MHz with the Nascom 2's wait state" used here.
- Recording writes CSW through the shared tape framework, as the other cores
  do; a recorded tape is played back through the same UART/tone decoder as
  the ROM's loader.
- `.cas` loading sends the monitor's record byte stream directly (without the
  256-byte zero leader of a W-written file); the ROM's `R` scanner accepts
  both, and recordings include the leader naturally.
