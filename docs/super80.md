# Dick Smith Super-80

Core id `super80` supports the Dick Smith Super-80 V1.2, V2.2, El Graphix 4, the colour-board Super-80M (8R0/V3.7)
and the 6845-based Super-80R (VDUEB) and Super-80V (enhanced VDUEB with the PCG).

## 1. Status

Built (2026-12-14):
- **Models and ROMs.** Six models as a `model` sync setting, each with its own ROMs from the firmware manager, plus
  the monitor ROM versions MAME offers (`bios`: V2.2/MDS/MDS upgraded, 8R0/V3.7/8R2-8R5, MCE original/upgraded).
  RAM is 16K, 32K or 48K (`ram`); when it is changed the monitor's switches C/D follow it unless set explicitly.
- **Hardware.** Z80 at 2 MHz, the 2 MHz video dot clock / 6 MHz pixel clock model, the memory map, ports &F0-&F2
  (and the &E0/&E4/&F0/&F4 decoding), the PIO keyboard at &F8-&FF, the four motherboard DIP switches, the green/white
  monochrome display, the Chipspeed colour board palette (White, Green, Composite, RGB) and the 6845 video with
  video/colour/PCG RAM banking on the R and V. 50 Hz PAL frames.
- **Video DMA.** On the original machines the display's half of each 50 Hz frame halts the CPU (2 MHz in the first
  half, halted in the second), so the effective speed is 1 MHz while the screen is on; port &F0 bit 2 turns the
  screen off and gives the CPU the full 2 MHz (the monitor does this while loading or saving). The picture is drawn
  in the frame with the machine's blank border.
- **Keyboard.** The 8 x 8 PIO matrix, every key named for its legend, the printed five-row on-screen keyboard,
  `.osk.super80` style, `default_bindings()`, and a test that every model's BASIC answers `PRINT 6*7` with 42.
- **Sound.** Port &F0 bit 3's speaker and the cassette monitor (the tape input's square wave) through `StereoSynth`
  at the CPU clock; 600 frames give exactly 12 s at 48 kHz.
- **Tape.** WAV and CSW on a `TapeDeck`; the relay (port &F0 bit 1) starts and stops playback with auto-play; the
  40 kHz CD4046/LM311 model (MAME's `kansas_r`) feeds port &F2 bit 0. The monitor's loader (Kansas City, 300, 600 and
  1200 baud via the BDF8/BDF9 bytes) and BASIC's `LOAD`/`SAVE` use the same signal; loader acceleration (on by
  default) skips the loader's software delay loops with the tape moved on by the same time and skips polling waits
  to the next PLL transition, reading every bit from the signal. Monitor SAVE/LOAD and BASIC SAVE/LOAD round-trip at
  300 and 1200 baud; TOSEC quickload `.ql` games (Cross Chase on V1.2 and V) load and draw; the MAME cassette
  software list's WAVs (600 baud, BDF8/BDF9 = 7C/02) load to the same memory in real time and accelerated.
- **Media.** `tape` (wav, csw) and `quickload` (ql, bin) slots; recordings are written back as CSW. Quickloads apply
  three seconds after insertion (MAME's delay) and autorun at &0000.
- **Services.** Memory domains (RAM, System Bus, High RAM, VRAM, Character ROM, CRTC Registers), Debuggable,
  Disassembler, Tracer, ExecHooks (including RAM access and port writes), OnScreenKeyboard, TapeDeck, DriveLight,
  MediaBay. Savestates versioned and deterministic.
- **Disks (29 December 2026).** The R and V have the UFDC disk board: a WD2793 at &38-&3B, a Z80 DMA at &30 that moves the bytes, the
  signals at &3E and the drive latch at &3F, with two 5.25-inch drives of 80 tracks (`imd`, `dsk`, `td0`; written back). The monitor has no
  command for disks: people started them with a program from tape, TwinBoot. **Start Disk**, a button of ours, does its work: it puts a small starter
  (`start_disk.asm`) at &0000, which finds out from the first sector whether the disk has the Super-80 DOS or CP/M 2.2. The three disks of
  MAME's list start on both models: CP/M 2.2 (`BIOS FOR SUPER 80 REV.01.01`), and the Super-80 DOS rev. 00.22 of 1985 (`s80dos`, which
  has the source of the DOS and TwinBoot itself; `s80dosb0`, with games, BASICs, Forth and Pascal).

## 2. The machines

| `model` | Machine | ROM/chargen | Video |
|---|---|---|---|
| `super80` (default) | Super-80 V1.2 | `super80.u26/u33/u42`, `super80.u27` (1K 2513) | 256 x 160 text in 384 x 240, 64 chars, green/white, DMA half-frame |
| `super80d` | Super-80 V2.2 (MDS variants) | `super80d.u26` (`super80f`/`super80g`), `super80.u33/u42`, `super80d.u27` (2K) | as V1.2 with inverse and the 128-character font |
| `super80e` | Super-80 El Graphix 4 | `super80e.u26`, `super80.u33/u42`, `super80e.u27` (4K) | 256-character font |
| `super80m` | Super-80 with colour board (8R0/V3.7/8R2-8R5) | `s80-8r0`/`s80-v37`/`s80-8r2..5`, chargen 0x1800 (`super80e.u27` + `super80d.u27`) | colour RAM at &FE00-&FFFF, RGB/composite palette, chargen select |
| `super80r` | Super-80R (VDUEB, 6845) | `super80r`/`super80s`, `super80.u33/u42`, `s80hmce.ic24` | MC6845 (type 2) 80 x 25, 7-dot chars, video RAM &F000-&F7FF, PCG |
| `super80v` | Super-80V (enhanced VDUEB, 6845/PCG) | `s80-v37v.u26/u33/u42`, `s80hmce.ic24` | 6845, banked video/colour RAM and PCG/character ROM at &F000-&FFFF |

The 6845 machines' frame is the CRTC's 110 characters x 312 raster lines at the 12 MHz / 7 character clock
(49.95 Hz, 40,040 CPU T-states); the originals use 50 Hz (40,000 T-states, the display stealing half while the
screen is on). The colour setting is cosmetic (White, Green, Composite, RGB; default Green); the R and V use the
same palettes and colour RAM.

## 3. Hardware as emulated

- **Memory.** 16K/32K/48K RAM at &0000 (DIP switches C/D select the monitor's stack/video page; the `ram` setting
  sets them when left at their defaults), 12K ROM at &C000-&EFFF, and on the M 4K high RAM at &F000-&FFFF.
  The reset start-of-day circuit mirrors the ROM into &0000-&2FFF until an M1 fetch at &C000 or above. On the R/V
  &F000-&F7FF and &F800-&FFFF bank video/colour RAM, PCG RAM and the character ROM as MAME's `super80_v.cpp`.
- **Ports.** &F0 (bits 0 cassette out, 1 relay 0=on, 2 screen on / 0=off (R/V: colour bank), 3 speaker, 4 PCG bank on
  R/V, 5 cassette LED), &F1 (video page and character set), &F2 (bit 0 the PLL's cassette input, bits 4-7 switches
  A-D), &F8-&FB/&FC-&FF the PIO (alternate C/D, B/A wiring); &DC (or &BC on the El Graphix) the Centronics status
  (no printer: reads &FF); the R/V's &10/&11 the 6845.
- **Video.** The original's 32 x 16 characters of 8 x 10 dots with each model's font and inversion rules, the colour
  board's per-cell colour byte (composite/RGB palettes from MAME's `super80m_palette`), and the 6845's rows,
  raster lines, start address, PCG/inverse characters and colour RAM. The active area is centred in the full raster
  so the blank border is on every side; the aspect is 4:3 through `VideoView`'s virtual size.
- **Keyboard.** The Z80 PIO's port A selects one of 8 rows (active low), port B reads the 8 columns; the PIO's
  bit-control interrupt match logic sees the columns through the added `Z80Pio::port_b_write`. The 300 Hz scan timer
  refreshes the keyboard, and the ROM's own scan reads the matrix. The 64 keys follow MAME's matrix and the
  printed typewriter rows.
- **Tape.** The tape deck's signal is sampled at 40 kHz (50 CPU cycles) into MAME's kansas filter/PLL state, exposed
  on &F2 as bit 0 (PLL), bit 1 (MDS flip-flop) and bit 2 (current wave state). The relay bit controls the motor and
  `auto_tape`; port &F0 bit 0 records into the deck (`Record Tape`/`Stop Tape`), and written tapes come back as
  CSW. Loader acceleration runs the same waveform timing in bigger steps while the monitor's C066 loop's delay loops
  (`LD A,(HL); LD A,(HL); DJNZ`) and port &F2 polling waits are skipped; every bit is still sampled from the
  simulated PLL signal and the resulting memory is identical to the real-time load.
- **Sound.** The speaker level (port &F0 bit 3) and the tape monitor level add deltas to `StereoSynth` clocked at
  2 MHz; a 50 Hz frame is 40,000 CPU clocks = 960 samples at 48 kHz.

## 4. References and licences

- MAME `src/mame/ausnz/super80.cpp`, `super80.h`, `super80_m.cpp`, `super80_v.cpp` (BSD-3-Clause,
  copyright-holder Robbbert): the models, ROM sets, memory map, ports, keyboard matrix, video modes/palettes, the
  6845 video and the cassette PLL timing. Ported in behaviour; the licence text is
  `licenses/MAME-super80-BSD-3-Clause.txt` and the notice row is in `THIRD-PARTY-NOTICES.md`.
- The local Super-80 monitor and BASIC ROMs and the machine's manual descriptions were read for the prompt, BASIC
  commands and loader protocol.
- Vitrine's own Z80, Z80 PIO (extended compatibly), CRTC 6845, tape deck, tape formats and StereoSynth.

## 5. Firmware

The files are local only (`tests/data/local/firmware/super80/<MAME set>_<file>`), never committed. The core declares
each file it uses with its SHA-1 and size; the firmware manager resolves them by content.

| Firmware id | File in MAME set | SHA-1 | Size |
|---|---|---|---|
| `super80.u26` | `super80.u26` | `2c4fcd943aa9bf7419d58fbc0e28ffb89ef22e0b` | 4096 |
| `super80.u33` | `super80.u33` | `2179a61f80372cd49e122ad3364773451531ae85` | 4096 |
| `super80.u42` | `super80.u42` | `d644ca3b399c1a8902f365c6095e0bbdcea6733b` | 4096 |
| `super80.u27` | `super80.u27` | `3667b97c6136da4761937958f281609690af4081` | 1024 |
| `super80d.u26` | `super80d.u26` | `87b94cc101a5948ce590211c68272e27f4cbe95a` | 4096 |
| `super80d.u27` | `super80d.u27` | `8096f21c914fa76df5d23f74b1f7f83bd8645783` | 2048 |
| `super80d.mds.u26` | `super80f.u26` | `b47298ee028924612e9728bb2debd0f47399add7` | 4096 |
| `super80d.mds_upgraded.u26` | `super80g.u26` | `69d7627033d62bd4e886ccc136e89f1524d38f47` | 4096 |
| `super80e.u26` | `super80e.u26` | `3ae30b3cab599fca77d5e461f3ec1acf404caf07` | 4096 |
| `super80e.u27` | `super80e.u27` | `ffaa6d6a2c5dacc5a6651514e6707175a32e83e8` | 4096 |
| `super80m.8r0.u26` | `s80-8r0.u26` | `750d984abc013a3344628300288f6d1ba140a95f` | 4096 |
| `super80m.8r0.u33` | `s80-8r0.u33` | `4951b127888c1f3153004cc9fb386099b408f52c` | 4096 |
| `super80m.8r0.u42` | `s80-8r0.u42` | `fe26b54dec14e1c4911d996c9ebd084a38dcb691` | 4096 |
| `super80m.v37.u26` | `s80-v37.u26` | `1765105df4e4af83d56cafb88e158ed462d4709e` | 4096 |
| `super80m.v37.u33` | `s80-v37.u33` | `0a2c25834074ce44bf12ac8532b4add492bcf950` | 4096 |
| `super80m.v37.u42` | `s80-v37.u42` | `f43fc47ddb5c12bffffa63488301cd5eb386cc9a` | 4096 |
| `super80m.8r2.u26` | `s80-8r2.u26` | `15647614be9300cdd2956da913e83234c36b36a9` | 4096 |
| `super80m.8r3.u26` | `s80-8r3.u26` | `c53f8eef82e8f943642f6ddfc2cb1bfdc32d25ca` | 4096 |
| `super80m.8r4.u26` | `s80-8r4.u26` | `f26b5ecc33fd44b05b1f199d79e0f072ec8d0e23` | 4096 |
| `super80m.8r5.u26` | `s80-8r5.u26` | `f352d54e84e94bf299726dc3af4eb7b2d06d317c` | 4096 |
| `super80r.u26` | `super80r.u26` | `8e275ecf5141b93f86e45ff8a735b965ea3e8d44` | 4096 |
| `super80r.u26s` | `super80s.u26` | `b3f4667633e0a4eb8577e39b5bd22e1f0bfbc0a9` | 4096 |
| `super80r.ic24` | `s80hmce.ic24` (shared with the V) | `7ba613d70a37a6b738dcd80c2bb9988ff1f011ef` | 2048 |
| `super80v.u26` | `s80-v37v.u26` | `ef66af9c44c651c65a21d5bda939ffa100078c08` | 4096 |
| `super80v.u33` | `s80-v37v.u33` | `04f355bea3470a7d9ea23bb2811f6af7d81dc400` | 4096 |
| `super80v.u42` | `s80-v37v.u42` | `57b0264c805da99234ab5e8e028fca456851a4f9` | 4096 |

## 6. Controls

Keyboard: `Key A`-`Key Z`, `Key 0`-`Key 9`, `Key Space`, `Key RETURN`, `Key Shift`, `Key CTRL`, `Key LOCK`,
`Key REPT`, `Key TAB`, `Key Line Feed`, `Key Backspace`, `Key ESC`, `Key BRK`, `Key DEL`, `Key At` (`@ `/``),
`Key Minus` (`-`/`=`), `Key Caret` (`^`/`~`), `Key Left Bracket`, `Key Right Bracket`, `Key Backslash`,
`Key Semicolon`, `Key Colon`, `Key Comma`, `Key Period`, `Key Slash`, `Key Left/Right/Up/Down`, `Key Fire`.
Tape: `Play Tape`, `Stop Tape`, `RTZ Tape`, `Next Tape Block`, `Prev Tape Block`, `Record Tape`. Power: `Reset`,
`Power`. The PC bindings are in `default_bindings()`; F-keys stay the host's hotkeys. The on-screen keyboard is the
five printed rows: ESC 1..0 - ^ BKSP / TAB Q..P [ ] LINE FEED / CTRL A..L ; : @ RETURN / SHIFT Z..M , . / \ SHIFT /
LOCK REPT SPACE BRK DEL FIRE arrows.

## 7. Settings

- Sync: `model` (super80, super80d, super80e, super80m, super80r, super80v), `ram` (16/32/48), `bios` (Automatic,
  V1.2, V2.2, MDS, MDSUpgraded, ElGraphix4, 8R0, V3.7, 8R2-8R5, MCE, MCEUpgraded, V3.7v), `accelerate_loaders`
  (default on), `auto_tape` (default on), `autorun` (default on), `switch_a`-`switch_d` (default A on, B off,
  C off, D on, matching MAME).
- Cosmetic: `volume`, `tape_volume`, `colour` (Green/White/Composite/RGB), `swap_char_gens` (Super-80M).

## 8. Media

- `tape`: `.wav` (any WAV sample rate the deck reader handles; the MAME `super80_cass` list's WAVs are 600 baud),
  `.csw`; recording writes CSW.
- `quickload`: `.ql`/`.bin` in the Super-80 quickload layout (7-byte header `FD 00 80 00 00 F9 01`, the name ended
  by &1A, four zero bytes, the last address little-endian, then the memory image from &0000), applied after three
  seconds and run from &0000.

## 9. Tests and results

`src/cores/super80/tests/super80_tests.cpp` (tag `[super80]`):
- the default model boots and draws its title (local); every model boots to its prompt (local);
- BASIC answers `PRINT 6*7` with 42 on the default and on every model (local);
- 16K/32K/48K RAM boot, and the MAME monitor ROM versions boot (local);
- a run is deterministic and a savestate halfway replays it;
- 600 frames give 12 s of 48000 Hz sound;
- TOSEC quickload games (Cross Chase) start on V1.2 and on V, and the R/V `.ql` on the V (local);
- the monitor loads the MAME software-list WAV in real time and accelerated to the same memory, with the tape
  monitor audible (local);
- monitor SAVE/LOAD round-trip at 300 and 1200 baud, and BASIC SAVE/LOAD round-trip (local);
- port &F0 bit 3 drives the speaker through StereoSynth.

Final results: `[super80]` 15 test cases / 371 assertions pass (and the 15 registered ctest cases pass); `[osk]`
2131 assertions, `[allcores]` 1598, `[z80pio]` 23 and `[firmware]` 967 pass; `vitrine-cli verify-determinism --core
super80` passes. A full ctest run was cut off by the 10-minute shell limit on the shared machine; the Super-80,
OSK, debugger/all-cores and firmware tags were run instead. CLI dumps were inspected: the original models show the
green title and prompt centred on black in 384 x 240, the R/V models the 6845 text in the full 770 x 312 raster, and
Cross Chase its title screen (`CROSS CHASE / FABRIZIO CARUSO / LURE THE ENEMIES INTO THE MINES / USE I J K L SPACE`);
600 frames give 12.0 s of 48 kHz stereo WAV (12.012 s on the V).

## 10. Open items

- **Disks:** the latch's drives C and D aren't fitted, and its 2 MHz bit (8-inch drives) is untried: no 8-inch disk is known. The
  283 programs of MAME's `super80_quik` list aren't in the archives that we could look in.
- The cassette loader's 600-baud software-list WAVs were decoded correctly; the ROM's own default baud is 300, so
  the test sets BDF8/BDF9 to 7C/02 as a user would. Real cassettes at 400/600 baud can be selected the same way.
- The exact real-hardware video raster/frame rate of the original is given as 50 Hz here (MAME's comment says
  48.8 Hz and models half-speed via a toggled HALT); the core models the half-frame DMA steal at 50 Hz as the brief
  asks.
- The loader acceleration skips the monitor's delay loops and polling waits; a loader written differently (not using
  those loops) loads in real time even with the setting on, which is safe.

## 11. Decisions

- **Frame timing.** Originals: 40,000 CPU cycles at 2 MHz = 50 Hz, with the second half halted while the screen is
  on (effective 1 MHz), matching MAME's 2 MHz pulsed at 48.8 Hz description and the brief's 50 Hz. R/V: the CRTC's
  110 x 312 characters at 12 MHz / 7 = 40,040 cycles (49.95 Hz).
- **Picture.** Active text centred in the full raster (384 x 240 originals; 770 x 312 6845 models) so the blank
  border of the monitor is visible on all sides; virtual size 4:3.
- **Keyboard and DIP coupling.** The 64-key matrix follows MAME's input ports; switches A-D are sync settings with
  MAME's defaults. Selecting 16K/32K RAM with the switches untouched also changes switches C/D so the monitor picks
  the matching RAM top.
- **Quickload.** Treated as a separate non-queued `quickload` MediaBay slot, with MAME's three-second apply delay and
  autorun at &0000; the `.ql` layout was decoded from the TOSEC Cross Chase files (the 7-byte prefix is constant,
  the name is ended by &1A, and the 16-bit field after the four zeros is the last address, payload size = last+1).
- **Loader acceleration.** Instead of reimplementing the ROM's baud calculation, it skips only the ROM's known
  delay-loop pattern and PLL-polling loops while advancing the tape and the 40 kHz PLL sampler over the same time,
  so the ROM still decodes every bit and the memory matches the real-time load. On by default.
- **Z80 PIO.** Extended with `port_b_write()` (the same public helper MAME's `z80pio_device` has) so the bit-control
  input-match interrupt sees the keyboard matrix; all existing users' tests still pass.
