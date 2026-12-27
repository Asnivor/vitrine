# Coleco Adam

Core id `adam`: the Coleco Adam home computer (and its ColecoVision cartridge mode). Vitrine's own core, with
MAME's Adam/ADAMnet drivers and MAME's `.ddp`/`.dsk` formats as the BSD-3-Clause reference; the shared Z80,
TMS9918, SN76489, MC6801, WD1793, floppy and synthesizer devices are reused.

## 1. Status

Built in one session (2026-12-18). What works:
- **The machine.** A Z80 at 3.579545 MHz (the 7.159090 MHz crystal / 2) with 64K main RAM plus the 64K expansion
  card (`expansion_ram`, on by default), the MIOC memory switch (port 60h-7Fh) choosing the SmartWRITER boot ROM,
  OS7, internal RAM, expansion RAM or the cartridge; EOS enabled by port 20h bit 1; the TMS9928A (16K VRAM, 284 x
  243 visible picture including borders, 60 Hz, real or ideal CPU access timing); the SN76489A (three tones and
  noise) mixed through `StereoSynth` at 48 kHz.
- **SmartWRITER.** The Adam's word processor boots from the local `wp_r80.rom` (or the optional ALF 1/2/3 + EOS
  ROMs assembled as MAME's boot region does), draws its cyan screen with the ruler at the top and the SmartKeys
  banner at the bottom, and types letters (Shift applies the shifted legends).
- **SmartBASIC from a `.ddp`.** TOSEC's `SmartBASIC v1.0 (1983)(Coleco).ddp` in the DDP slot boots through the
  DDP 6801 and the master 6801 to the banner and prompt; typing `PRINT 6*7` answers `42`.
- **SmartBASIC from a `.dsk`.** TOSEC's `SmartBasic v1.0 (1983)(Coleco - LMI).dsk` boots through the WD2793 and
  its 6803 to the same prompt; `SAVE ZZZ` writes the disk image and the host's write-back (`Session::written_media`)
  returns a 160K `.dsk` with the new file. The disk services report the 40 x 1 x 8 x 512 geometry, drive steps and
  the drive light.
- **A game from a `.dsk`.** `Super Subroc (1984)(Sega - Coleco).dsk` boots to its skill selection screen.
- **ColecoVision cartridges.** `.col`/`.rom`/`.bin` in the cartridge slot (game mode: MIOC = 0Fh, OS7 at
  0000h-1FFFh, internal RAM at 2000h-7FFFh, cartridge ROM at 8000h-FFFFh); "Cartridge Reset" enters the mode.
  Donkey Kong reaches its splash/title screen, the keypad selects an option and starts the game, and its music
  plays through the SN76489A.
- **ADAMnet.** The serial network is cycle-timed from the Z80's clock: the master 6801 (DMA bridge into Z80 RAM
  over P1/P4 address, P2 `_DMA`/`_BWR`, P3 data and OS3/IS3), the keyboard 6801 running its own firmware and the
  13 x 8 matrix, the Digital Data Pack 6801 (two drives, waveform from `.ddp`), two disk controllers (6803 +
  WD2793 + `FloppyDrive`/`FluxDisk`) and the printer 6801 (its real firmware; mechanics stubbed).
- **Controls.** Every Adam keyboard key as a controller button (SmartKeys I-VI, WILD CARD, UNDO, cursor keys,
  MOVE/COPY, STORE/GET, PRINT, INSERT, DELETE, CLEAR, HOME, CONTROL, SHIFT, LOCK and the full matrix), the
  on-screen keyboard `.osk.adam` in six real physical rows with wide SPACE/RETURN/SHIFT, both ColecoVision
  controllers (joystick directions, B1/B2 and the 12-key keypad each: `P1 Up`... `P2 Keypad #`), Power, Reset and
  Cartridge Reset, and PC default bindings for the keyboard and both pads.
- **Services.** Memory domains (RAM, Expansion RAM, System Bus, VRAM, VDP Registers, Cartridge ROM), Z80
  disassembly/trace/exec hooks/port and RAM hooks, on-screen keyboard, drive light, drive activity, disk info,
  cartridge info, sound-chip log (SN76489A, VGM), savestates (including every 6801 and the media write state) and
  the determinism/savestate replay test.

Not done / open items (see §10): DDP **recording/write-back** (the DDP 6801's write path is not modelled; MAME's
`adam_cas` is read-only too), the printer's mechanical model (only the 6801 firmware and status/lines), SPI
(not fitted), and the 320K/720K/1.44M controller ROMs are declared and selectable but only the 160K board is
exercised by tests. TOSEC files that are not one of MAME's four exact sizes (for example the 164352-byte `.dsk`
files with a 512-byte header, such as Buck Rogers) are rejected as not Adam `.dsk` images, as MAME's format does.

## 2. The machine

| Item | Detail |
|---|---|
| CPU | Z80, 3.579545 MHz, 59736 T-states per 60 Hz frame |
| Video | TMS9928A, 16K VRAM, 342 x 262 dots, 284 x 243 visible (with border), NMI interrupt |
| Sound | SN76489A at 3.579545 MHz / 16 tick, variant 0x0009 / 16-bit noise, mono through StereoSynth 48 kHz |
| RAM | 64K main (0000h-FFFFh as switched) + 64K expansion card |
| OS ROMs | OS7 (8K, ColecoVision BIOS), SmartWRITER boot region (wp_r80 32K, or ALF 1/2/3 + EOS) |
| ADAMnet | Master, keyboard, DDP, two FDC 6803s and printer, each at 1 MHz (4 MHz crystal / 4), 62.5 kbit/s |
| Media | Cartridge (`.col`, `.rom`, `.bin`), two disks (`.dsk`), two DDPs (`.ddp`) |

### Memory banking (MIOC)

Port 60h-7Fh latches the MIOC byte. Low two bits pick the low half (0000h-7FFFh):

| Low bits | Low 0000h-7FFFh |
|---|---|
| 0 | SmartWRITER boot ROM (region 0xA000 in MAME's map) |
| 1 | internal RAM |
| 2 | expansion RAM (if fitted) |
| 3 | OS7 at 0000h-1FFFh, internal RAM at 2000h-7FFFh |

High two bits (bits 2-3) pick the high half (8000h-FFFFh):

| High bits | High 8000h-FFFFh |
|---|---|
| 0 | internal RAM |
| 1 | expansion ROM |
| 2 | expansion RAM (or the game cartridge in game mode) |
| 3 | cartridge ROM (0000h + offset) |

Reset clears the MIOC (SmartWRITER mode); Cartridge Reset sets MIOC = 0Fh (OS7 + internal RAM + cartridge in game
mode). The boot region is 40K in MAME's order: ALF at 0000h/2000h/4000h, EOS first 8K at 8000h and second 8K at
6000h, then wp_r80.rom 32K at 0000h over the first 32K; EOS is banked in at 6000h-7FFFh when the ADAMnet control
latch's bit 1 is set.

### I/O ports

| Port | Read | Write |
|---|---|---|
| 20h-3Fh | ADAMnet control latch (low 4 bits) | bit 0: network reset pulse; bit 1: EOS enable |
| 60h-7Fh | MIOC low 4 bits | MIOC |
| 80h-9Fh | - | keypad mode |
| A0h-BFh | bit 0 = 1: VDP status; 0: VDP data | bit 0 = 1: VDP control; 0: VDP data |
| C0h-DFh | - | joystick mode |
| E0h-FFh | controller (bit 1 selects P1/P2; keypad nibble + fire 2, or directions + fire 1) | SN76489A byte |

### Video and sound

The shared TMS9918 draws all modes with the border; the core passes the TMS9928A model, the Z80 cycle count
converted to dots (3:2), and the VDP interrupt to the Z80's NMI. The palette is Datasheet, Memu or Monochrome; the
screen is shown in the 4:3 TV aspect. The SN76489A is the shared device set to the 16-bit-noise variant used by the
Adam (same as the SC-3000's), mixed through `StereoSynth`; the sound-chip log records its bytes.

## 3. ADAMnet

The network is an open-collector serial line (wired-AND of the transmitters). Each 6801's SCI uses RMCR = 4
(16 cycles per bit) and the CPUs are stepped instruction by instruction, so the core keeps each device's
transmitted level changes as (time, level) events and each receiver's SCI sample times as timestamps; samples are
answered with the bus's level at their exact time. The Z80's `net_target` is accumulated at 1 MHz from its
T-states.

- **Master 6801:** P1 is BA's high byte and P4 its low byte; P2 bit 0 is `_DMA` (low = DMA active), bit 2 `_BWR`
  (low = write Z80 RAM, high = read), P3 the data byte. OS3 strobes on P3 accesses (write when OSS = 1, read when
  OSS = 0) and IS3 latches P3 into the master's input latch. The Z80 port 20h bit 0 high-to-low resets the devices.
- **Keyboard 6801:** the unmodified keyboard firmware scans the 13 Y rows (P3 low 8 and P4 low 5) by 8 X bits on P1
  (active low), including the modifier keys (CONTROL, SHIFT, LOCK, HOME) and repeat.
- **Digital Data Pack:** `DdpImage` reconstructs MAME's two tracks of 131 blocks (128 data blocks + 3 at 128-130)
  with HE headers, 16-bit checksums and the 922-byte sync run, then phase-encodes bit cells of 2240 ticks (1/3 us,
  70 us at 20 ips); a 1 has a mid-cell transition 992 ticks in. The 6801's speed, motor, brake, track and read
  lines drive a position in ticks; `ddp1`/`ddp2` take `.ddp` files.
- **Disk controllers:** each drive has a 6803 (4K firmware mirrored at 8000h-FFFFh, 1K external RAM) and a WD2793
  at 0800h/1800h/2800h/3800h/4800h/5800h/6800h/6C00h/7800h/7C00h (mirrored every 400h), its INTRQ on the 6803's
  NMI; P1 gives density/side/select/motor and P2 the network TXD. `disk1`/`disk2` take `.dsk` images: 160K (40 x 1
  x 8 x 512), 320K (40 x 2 x 8 x 512 side-major), 720K (80 x 2 x 9 x 512, 3.5" interleave) and 1.44M (80 x 2 x 18
  x 512), loaded into the shared `FluxDisk`/`FloppyDrive`; writes come back through `MediaBay::written` as `.dsk`.
- **Printer:** the daisy-wheel printer's 6801 firmware runs on the network; its sensor/status lines are stubbed
  ready and no print mechanism is attached. SPI (the optional serial card) is not fitted.

## 4. Media

Five slots, in order: `cartridge` (`.col`, `.rom`, `.bin`), `disk1` (`.dsk`), `disk2` (`.dsk`), `ddp1` (`.ddp`),
`ddp2` (`.ddp`). Media queues (adding several files to a slot) work through the standard `MediaBay`. A cartridge
insert or eject powers the computer on. Disk write-back returns the written `.dsk` with the entry's name/path;
`DiskInfo` analyses the loaded flux disk and `DriveActivity` reports track steps and motor state ("5.25inch" or
"3.5inch" chosen from the disk's geometry). Savestates include the media queues, every 6801, the DDP positions and
the disk's written-sector state, and remount the media on load.

## 5. Controls

- **Keyboard:** 74 controls named as MAME's `kb.cpp` table (`Key 1`...`Key 0`, `Key Q`...`Key M`, `Key SmartKey I`
  ... `Key SmartKey VI`, `Key WILD CARD`, `Key UNDO`, `Key MOVE/COPY`, `Key STORE/GET`, `Key PRINT`, `Key INSERT`,
  `Key DELETE`, `Key CLEAR`, `Key HOME`, `Key ESC/WP`, arrows, `Key SHIFT`, `Key CONTROL`, `Key LOCK`, `Key TAB`,
  `Key RETURN`, `Key Space`, `Key BACKSPACE`, punctuation). On-screen keyboard style `adam`, six rows:
  SmartKeys/WILD CARD/UNDO; ESC/WP + number row + BACKSPACE; TAB + QWERTY + brackets; CONTROL + A row + RETURN;
  SHIFT + Z row + CLEAR/INSERT/DELETE; LOCK + MOVE/COPY + STORE/GET + wide SPACE + PRINT + HOME + arrows.
- **Controllers:** `P1 Up/Down/Left/Right/B1/B2` and `P1 Keypad 0-9/*/#`; the same for P2. In keypad mode the
  keypad nibble is active-low and bit 6 is the second fire button; in joystick mode bits 0-3 are the directions
  and bit 6 the first fire button (all active low).
- **Power:** `Reset` (SmartWRITER mode), `Cartridge Reset` (game mode), `Power` (cold boot).
- **Default bindings:** PC letters/digits/punctuation, arrows, Return/Space/Tab/Backspace, Shift, Ctrl, CapsLock,
  Escape, Insert/Home/Page Up/Delete/End/Page Down as the Adam editing keys, SmartKeys I-VI on Ctrl+1..6, WILD
  CARD Ctrl+7, UNDO Ctrl+8, both pads on Pad1/Pad2 plus P1 on arrows/Z/X and the numeric keypad, Ctrl+R Reset and
  Ctrl+Shift+R Cartridge Reset.
- **Monitor:** the bezel choice is the period TV (`tv`), the Adam's usual display; it also has an RGB output.

## 6. Settings

Sync settings (part of the savestate identity):
- `fdc`: `160K` (default), `320K`, `720K`, `720K FastPack`, `1.44M` — selects the controller firmware id
  (`adam.fdc`, `adam.fdc.320ta`, `adam.fdc.a720dipi`, `adam.fdc.fp720at`, `adam.fdc.mihddd`) and drive profile.
- `expansion_ram`: true/false (64K expansion card).
- `vdp_timing`: `Real` (the TMS9928A's own slots) or `Ideal`.

Cosmetic settings: `palette` (Datasheet / Memu / Monochrome), `sound_volume`.

## 7. Firmware

All files are local; the host's firmware manager resolves them by SHA-1. Every file the core can use is declared
(`src/cores/adam/firmware.cpp`; the generated table is also in [firmware.md](firmware.md)):

| Id | What | Needed | Size | Known SHA-1s |
|---|---|---|---|---|
| `adam.os7` | ColecoVision BIOS / OS7 (os7.u2) | required | 8192 | `45bedc4cbdeac66c7df59e9e599195c778d86a92` |
| `adam.master` | ADAMnet master 6801 (master rev a 174b.u6) | required | 2048 | `0426e6eaf18c2be9fe08066570c214ab5951ee14` |
| `adam.keyboard` | Keyboard 6801 (keyboard.u2) | required | 2048 | `83162ffc75847328a05429135b728a63efb05b93` |
| `adam.ddp` | DDP 6801 (tape rev a 8865.u24) | required | 2048 | `b970f11e8f443fa130fba02ad1f60da51bf89673` |
| `adam.fdc` | Disk controller 6803 (adam disk u10 ad 31 rev a 09-27-84.u10) | required | 4096 | `1cb68891c3af80e99efad7e309136ca37244f060` |
| `adam.printer` | Printer 6801 (printer.u2) | required | 2048 | `32b40679749ad0317c2c9ee9ca619fad6d850ce7` |
| `adam.wp_r80` | SmartWRITER R80 boot ROM (wp_r80.rom) | optional* | 32768 | `d4aec4efe1431e56fe52d83baf9118542c525255` (bad dump) |
| `adam.alf1` | ALF boot ROM 1 (alf @1 rev 57) | optional* | 8192 | `ebdafad6e268e7ed1674c1fb89607622748a5b36` |
| `adam.alf2` | ALF boot ROM 2 (alf @2 rev 57) | optional* | 8192 | `661cdf36d9699d6c21c5f9e205ebc41c707359dd` |
| `adam.alf3` | ALF boot ROM 3 (alf @3 rev 57) | optional* | 8192 | `d25d32ab6c8fafbc21b4b925b3e644fa26d111f7` |
| `adam.eos` | EOS 6 rev 57 (eos 6 rev 57 08dd.u22) | optional* | 16384 | `28c7616cd02e4286f9b4c1c4a8b8850832b49fcb` |
| `adam.fdc.320ta` | 320K controller (320ta.u10) | optional | 4096 | `dde583e0d18ce4406e9ea44ab34d083e73ee30e2` |
| `adam.fdc.dbl24` | 320K controller (dbl2-4.u10) | optional | 4096 | `43d5710e4fb05f520e813869a049585b41ada86b` |
| `adam.fdc.pmhd` | 320K controller (pmhdfdc.u10) | optional | 4096 | `bc8dd00dd5cde9500a4cd7dc1e4d74330184472a` |
| `adam.fdc.a720dipi` | 720K controller (a720dipi 7607 mmsg =c= 1988.u10) | optional | 4096 | `15b3aaebba38af84f6a1a6ccdf840ca3d58635da` |
| `adam.fdc.fp720at` | 720K controller (fastpack 720a,t.u10) | optional | 4096 | `e593a89d7c6e7ea99e7ce376ffa2732d7b646d49` |
| `adam.fdc.mihddd` | 1.44M controller (1440k micro innovations hd-dd.u10) | optional | 4096 | `f6df22339c93dca938b65d0cbe23abcad89ec230` |
| `adam.fdc.doug` | Controller (adam_fdc_doug.u10) | optional | 4096 | `e40304cbb6b9f174d9f5762d920983c79c899b3e` |

\* The Z80 boot region needs either `adam.wp_r80` or `adam.alf1` + `adam.alf2` + `adam.alf3` + `adam.eos`; the
core throws a clear error at creation if none resolves. The wp_r80 dump is marked bad because its combined dump
has a known issue in MAME's list, but it is the local file the SmartWRITER tests use.

## 8. Tests and results

`src/cores/adam/tests/adam_tests.cpp`, tag `[adam]`; local-file tests carry "(local)" and skip if a file is
missing.
- Firmware declarations: ids unique, descriptions, lowercase 40-hex SHA-1s and sizes; required files resolve and
  their sizes match a known dump; settings schemas.
- SmartWRITER: boots (varied picture), save/load state replay matches, typing letters changes the screen, and
  shifted letters differ from unshifted ones.
- Controllers/bindings/OSK: six rows, SPACE/RETURN/SHIFT widths, every on-screen key and both pads' controls exist
  as buttons, default bindings cover the keyboard and pads.
- SmartBASIC from `.ddp`: boots to the SmartBASIC banner (about 4440 frames) and `PRINT 6*7` produces a `42` line
  on the VDP name table.
- ColecoVision cartridge: Donkey Kong reaches its splash/title screen, the keypad starts a game, and the music's
  audio peak is above the silence threshold.
- Disk: SmartBASIC boots from `.dsk` (about 660 frames), `10 PRINT 42` and `SAVE ZZZ` leave a modified 160K image
  that contains the new name in `written_media`; the disk services report geometry, steps and the light.
- Disk game: Super Subroc boots to its skill screen.
- Sound: SN76489A sound-chip log records writes with `logged_frame_cycles == 59736`; 600 frames give 480618 stereo
  frames at 48 kHz (10.013 s), peak above silence.
- Determinism: `verify_determinism` (90 frames, seeded input) passes; a state saved with a disk and cartridge in,
  reloaded mid-run and replayed gives the same digest, and save/load/save is byte-identical.
- `tests/roms/adam` is our own set of ROMs, for the Z80 and all five 6801s, and runs with no firmware. It found two faults in
  the network: a byte the master wrote with the port's own strobe landed one late (Coleco's ROM strobes with a read, so never
  showed it), and a device reset in the middle of a low bit held the line down for good.
- Shared device tests: `src/devices/bus/adamnet/tests/adamnet_tests.cpp` (tag `[adamnet]`) checks the DDP waveform
  layout, headers, checksums, sync run, track mapping and lengths; `[m6801]` adds IS3 latch/flag/IRQ2 masking, OS3
  strobes and the timestamped serial hooks.

Commands and results (2026-12-18):
- `scripts/build.ps1 -NoTest -Target vitrine_cli`, `vitrine_tests` and `vitrine` — exit 0.
- `vitrine_tests.exe "[adam]"` — 10 tests, 1353 assertions, all pass (about 3 m 22 s in the debug build).
- `vitrine_tests.exe "*SmartBASIC from a DDP*"` — passes (about 1 m 34 s in the debug build).
- `vitrine_tests.exe "[m6801],[adamnet]"`, `"[osk],[firmware],[m6801]"`, `"[allcores]"` — all pass.
- CLI audio: 600-frame `--dump` WAV = 480618 stereo frames at 48 kHz (10.013 s); Donkey Kong's gameplay WAV has
  audible output (peaks ~1000-9000) after starting a game.
- Screenshots checked: SmartWRITER (typed text and shift), SmartBASIC DDP prompt with `42`, SmartBASIC disk prompt
  with SAVE, Super Subroc skill screen, Donkey Kong splash/option/gameplay.

## 9. References and licences

- MAME `src/mame/coleco/adam.cpp`, `adam.h` (Curt Coder): the MIOC banking, memory map, I/O ports, master 6801
  DMA, controllers and the input map; `src/devices/bus/adamnet/*` (Curt Coder): the ADAMnet bus, master, keyboard
  matrix, DDP, FDC and printer; `src/lib/formats/adam_cas.cpp` (Curt Coder): the `.ddp` waveform and track
  layout; `src/lib/formats/adam_dsk.cpp` (AJR): the `.dsk` geometries, interleaves and write-back layout. All
  BSD-3-Clause; see `licenses/MAME-adam-BSD-3-Clause.txt` and the `THIRD-PARTY-NOTICES.md` row. Ported files keep
  the MAME notice first, then `// Derived from: ...` and `// Modifications:`.
- The shared devices: `devices/cpu/z80`, `devices/cpu/m6801` (extended backwards-compatibly with OS3/IS3 and
  timestamped serial hooks), `devices/video/tms9918`, `devices/sound/sn76489`, `devices/sound/synth`,
  `devices/storage/floppy` (WD1793, `FloppyDrive`, `FluxDisk`, analysis).
- Vitrine's own code is GPL-3.0-or-later.

## 10. Open items and decisions

Open items:
- **DDP write-back/recording** is not modelled. Reading `.ddp` images (its use in SmartBASIC and games) works; the
  drive's write path and a tape image written back by the core are not implemented (MAME's format is read-only as
  well). `MediaBay::written` therefore returns nothing for DDP slots.
- **Printer mechanics** are stubbed: the 6801 firmware answers on ADAMnet and its status lines read ready; no
  print mechanism or paper output device is modelled.
- **SPI** (the Adam's optional serial interface) is not fitted.
- **Larger disk boards** (`320K`, `720K`, `720K FastPack`, `1.44M`): formats load and their controller ROM ids are
  declared, but no local test disk exercises them; only the 160K board is tested end to end.
- **Non-MAME `.dsk` files** (164352-byte files with a 512-byte header, 262144/278528-byte odd sizes) are rejected,
  matching MAME's exact-size check.
- The **`wp_r80`** combined ROM is marked a bad dump in MAME; the ALF+EOS split files are declared as the
  alternative, and both boot paths are implemented but only the wp_r80 path has local files here.

Decisions:
- The ADAMnet devices live in one shared folder `src/devices/bus/adamnet/` (`adamnet.h/.cpp`, `ddp_image.h/.cpp`)
  with a README and their own `[adamnet]` tests, because the master, keyboard, DDP, FDC pair and printer are one
  bus and share the serial line and timing.
- The MC6801 core was extended rather than forked: OS3/IS3 (used by the master's DMA), the IRQ2 mask, interrupt
  entry cycle accounting, deferred RX samples and timestamped TX events are backward-compatible (the MC-10 tests
  still pass). This avoids a private copy of the CPU and lets all 6801s be first-class savestate members.
- The DDP and FDC devices run the real 6801/6803 firmware rather than high-level emulation; the cycle-timed serial
  line and the DDP phase waveform are what make SmartBASIC and the disk boot unmodified.
- The on-screen keyboard uses the Adam's real six physical rows (not a generic 4-row layout), with the wide SPACE,
  RETURN and SHIFT keys, and its controls are MAME's names so the same button ids work in tests, movies and the
  on-screen keyboard.
