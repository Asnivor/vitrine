<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Ohio Scientific Superboard II, Challenger 1P and Compukit UK101

## Status

The `osi` core boots the **Superboard II Model 600**, the **Challenger 1P Series 2** and the **Compukit UK101**
to their monitors (`D/C/W/M ?` on the OSI machines, the `(M)onitor / (C)old Start / (W)arm Start` menu on the
UK101), cold-starts Microsoft BASIC on all three and answers `PRINT 6*7` with `42` typed through the
controller's buttons. It shows the character display in a TV-style 4:3 raster with the blank border, including
the 1P's colour RAM and 64-column mode. The MC6850 ACIA and 300-baud Kansas City cassette work in both
directions: TOSEC `.lod` monitor records load through the monitor's `L` (Cross Chase reaches its title
screen), recorded tapes load as WAV, CSW and `.lod`, and BASIC `SAVE` + `LIST` recorded to a blank tape
`LOAD`s and `RUN`s on a fresh machine to print `42`. The Superboard II's 4-bit DAC on the keyboard latch and
the 1P's 630 tone generator sound; the UK101 is silent as the hardware is. The core has the full keyboard,
on-screen keyboard, savestates, deterministic replay, debug services and the shared tape deck.

Not implemented: the Challenger 1P MF's floppy controller (not working in MAME either), the Superboard II's
optional 610 PIAs and RS-232, the UK101's sound option, a printer, and the exact analog CR filter of the
Superboard II DAC (its 37 kHz corner is above the audio band and is left to the band-limited synthesis).

## The machines

| `model` | CPU | ROMs | Display | RAM (`ram`, default) |
|---|---|---|---|---|
| `Superboard II` (default) | 6502 at 0.98304 MHz (MAME's X1/4) | SYNMON (`monde01`), 8K Microsoft BASIC, `chgsup2` character ROM | 32 x 32, 16 x 8 dots a character, monochrome | 4K or 8K (MAME's); 16K, 20K and 32K also offered
| `Challenger 1P` | 6502 at 0.98304 MHz | the same ROM set | 32 x 32 or 64 x 16 (`D800` bit 0), colour RAM at `D400-D7FF` (`D800` bit 1), 630 palette | 8K or 20K (MAME's); 4K, 16K and 32K also offered |
| `UK101` | 6502 at 1 MHz (8 MHz / 8) | MONUK02 (64 x 16 final, or the 32 x 32 prototype), its own BASIC chips, `chguk101` character ROM | 64 x 16, 8 x 16 dots a character, monochrome | 4K or 8K (MAME's); 16K, 20K and 32K also offered |

The UK101's A800 BASIC chip is the same 2716 as the Superboard II's `basus02.u10` (MAME's `basus02.ic10`,
one SHA-1). `basic` selects MAME's original `basus03.u11` or the fixed `basic3.rom` at B000 on the OSI
machines; `monitor` selects the UK101's final or prototype MONUK02. The machine's frame rate is 60 Hz on the
OSI machines (X1/256/256 = 3,932,160 / 65,536) and 50 Hz on the UK101.

## Hardware as emulated

- **6502** through the shared cycle-stepped NMOS core at the clocks above: 16,384 CPU cycles a 60 Hz frame
  on the OSI machines, 20,000 a 50 Hz frame on the UK101.
- **Memory map.** RAM at `0000` up to the fitted size (4, 8, 16, 20 or 32 KB, contiguous); 8K BASIC at
  `A000-BFFF`; 1K video RAM at `D000-D3FF`; the 1P's 1K colour RAM at `D400-D7FF`; the 8 x 8 keyboard at
  `DF00` (the UK101 decodes `DC00-DFFF`); the 6850 at `F000-F001` (the UK101 mirrors it through `F0FF`);
  the monitor at `F800-FFFF`. The 1P also decodes `C704-C70F` (its optional PIAs, no card fitted), `D800`
  (video mode and colour enable, DAC gate) and `F7C0` / `F7E0` (the 630 board's tone generator). Unmapped
  reads return `FF`; writes to ROM are ignored.
- **Keyboard.** The 8 x 8 matrix, active-low rows selected by a write to the latch and columns read back;
  `SHIFT LOCK` is a latching toggle (press it first to type capitals, as on the real machine), the other
  keys momentary. The monitor's polled scan routine drives the matrix, and a read counts as polling the
  machine for lag detection.
- **ACIA and cassette.** The shared MC6850 at `F000` runs at 4800 Hz, the monitor programming it for /16
  (300 baud, 8N1). The Kansas City modulator and demodulator follow MAME's `osi.cpp`: a 4800 Hz timer
  toggles the tape output every tick for a 1 (2400 Hz) and every two for a 0 (1200 Hz), a 40 kHz sampler
  measures the input's half-periods (under 12 ticks is a 1) and drives the ACIA's RXD pin, whose receiver
  samples at the middle of each 300-baud bit. The timers are scheduled on exact integral sub-ticks of the
  CPU clock. Recording takes the transmitter's framed bytes and turns them into the tape deck's signal.
- **Video.** The 512 x 256 active picture is rendered from the video RAM, character ROM and (1P) colour
  RAM exactly as MAME's `osi_v.cpp`: 32 x 32 with 16-dot-wide characters on the Superboard II, 32 x 32 or
  64 x 16 (8-dot characters, doubled scanlines) plus the 1P's 10-entry palette on the Challenger 1P, and
  64 x 16 on the UK101. The picture is fed a dot at a time to the shared `CrtMonitor` as a 576 x 288-signal
  raster at the machine's rate, giving a 576 x 432 (4:3) display with a blank border all round (5.5%).
- **Sound.** The Superboard II and 1P have the 4-bit resistor DAC on keyboard-latch bits 2-5, gated by the
  `Sound` toggle (off by default, as MAME's F1 is: the keyboard scan would otherwise screech), through the
  band-limited synth. The 1P adds the 630 board's tone generator: a byte at `F7C0` sets 49152 / data Hz and
  `F7E0` bit 1 enables the square wave; both mix into the shared `StereoSynth` at 48 kHz. The UK101 is
  silent.

## References and licences

- **MAME** `src/mame/osi/osi.cpp`, `osi.h` and `osi_v.cpp`, BSD-3-Clause, copyright-holders **Curt Coder,
  Robbbert and Wilbert Pol**: the memory maps, keyboard matrix and legends, video modes, palette, sound
  interfaces, cassette timer model, ROM identities and SHA-1s. Ported in `src/cores/osi/*`; see
  `THIRD-PARTY-NOTICES.md` and `licenses/MAME-osi-BSD-3-Clause.txt`.
- The machine's monitor and BASIC ROM behaviour (the `D/C/W/M ?` prompt, the monitor's `L` command and
  the `$0203`/`$0205`/`$FB` flags, the 64 x 16 UK101 menu, the BASIC `SAVE` echo) was read from the local
  ROM disassemblies and checked by running them.

## Firmware

Local only (`tests/data/local/firmware/osi/`), never committed. Each declared by SHA-1.

| Firmware id | File | Size | SHA-1 |
|---|---|---:|---|
| `osi.basus01` | `sb2m600b_basus01.u9` | 2048 | `b41bf24b4470b6e969d32fe48d604637276f846e` |
| `osi.basus02` | `sb2m600b_basus02.u10` | 2048 | `1397f0dc170c16c8e0c7d02e63099e986e86385b` |
| `osi.basus03` | `sb2m600b_basus03.u11` (original B000) | 2048 | `f5e8ee93a5e0656657d0cc60ef44e8a24b8b0a80` |
| `osi.basic3` | `sb2m600b_basic3.rom` (fixed B000) | 2048 | `11407eb24d1ba7afb889b7677c987e8be1a61aab` |
| `osi.basus04` | `sb2m600b_basus04.u12` | 2048 | `71f210163e4268cba2dd78a97c4d8f5dcebf980e` |
| `osi.monde01` | `sb2m600b_monde01.u13` (SYNMON) | 2048 | `4a0241c4015b94c436d0f0f58b3dd9d5207cd847` |
| `osi.chgsup2` | `sb2m600b_chgsup2.u41` | 2048 | `87c6271497c5b00a974d905766e91bb965180594` |
| `osi.basuk01` | `uk101_basuk01.ic9` | 2048 | `b2c3d1af0c4f3cead1dbd44aaf5a11680880f772` |
| `osi.basuk03` | `uk101_basuk03.ic11` | 2048 | `54bd33522a5d1991086eeeff3a4f73c026be45b6` |
| `osi.basuk04` | `uk101_basuk04.ic12` | 2048 | `dca78be4b98317413376d69119942d692e39575a` |
| `osi.monuk02` | `uk101_monuk02.ic13` (final) | 2048 | `74f0934014fdf83d33c8d3579e562b53c0683270` |
| `osi.monuk02_alt` | `uk101_monuk02_alt.ic13` (prototype) | 2048 | `2bbbcd0ca18103fd68afcf64a7483653b925d83e` |
| `osi.chguk101` | `uk101_chguk101.ic41` | 2048 | `baa66a7a48e4d62282671ef53abfaf450b888b70` |

`sb2m600b_c2 c4 synmon.rom` in the local set is another OSI monitor not used by these models and is not
declared.

## Controls and settings

Controls: the 52 matrix keys as named buttons with their legends (`Key A`..`Key Z`, `Key 0`..`Key 9`,
`Key Shift Lock`, `Key Left Shift`, `Key Right Shift`, `Key Esc`, `Key Ctrl`, `Key Repeat`, `Key Space`,
`Key Return`, `Key Rub Out`, `Key Line Feed` — `Key Caret` with `^` on the UK101 — and the punctuation
keys), `Reset`, `Power`, `Sound` (Superboard II and 1P), and the tape transport: `Play Tape`, `Stop Tape`,
`RTZ Tape`, `Next Tape Block`, `Prev Tape Block`, `Record Tape`.

The on-screen keyboard (`.osk.osi`) follows the printed five rows, with wide SHIFT, RETURN and SPACE keys
and shifted symbols on the key tops. `default_bindings()` puts the keys on a PC keyboard (SHIFT LOCK on
CapsLock, `'` for the OSI `:`/`*` key, Backspace for RUB OUT, Backquote for LINE FEED/`^`, Right Alt for
REPEAT).

| Sync setting | Values / default | Meaning |
|---|---|---|
| `model` | `Superboard II` (default), `Challenger 1P`, `UK101` | machine, clock, video and frame rate |
| `ram` | 4, 8, 16, 20, 32 KB (defaults 4 on Superboard II/UK101, 8 on 1P) | RAM fitted at `0000` |
| `basic` | `Original` (default), `Fixed` | MAME's B000 BASIC chip (OSI machines) |
| `monitor` | `MONUK02` (default), `MONUK02 32x32` | UK101 monitor ROM |
| `accelerate` | `true` (default) | loader acceleration: while the loader polls the ACIA status the cassette clocks are run on to the next byte, every bit decoded from the waveform |

Cosmetic setting `tape_output`: `wav` (default) or `lod`, what `MediaBay::written()` returns for a
recorded tape.

## Media

- Slot `tape` (id `tape`): `.lod` (TOSEC's text: monitor records `.0200/A2<CR>...` or a BASIC listing, sent
  as 300-baud 8N1 Kansas City tones with a mark leader), `.wav` and `.csw`.
- To load a monitor `.lod`: at the `D/C/W/M ?` prompt press `M`, insert the tape, press `L` (the monitor's
  load command), then `Play Tape`. The address and `G` at the end run the program.
- To record and round-trip a BASIC program: type `SAVE`, RETURN (which turns echo to the ACIA on), then
  `LIST`, RETURN; `Stop Tape` ends the recording. `written()` gives a WAV or `.lod` depending on
  `tape_output`. On a fresh machine type `LOAD`, RETURN, `Play Tape`; when the program has come in, press
  SPACE to return input from the ACIA to the keyboard, then `RUN`, RETURN. The tape carries the monitor's
  ten NUL padding bytes after each CR, as the real monitor does.

## Tests and results

`vitrine_tests.exe "[osi]"` passes 12 test cases (24672 assertions; cases needing local firmware or media
say `(local)` and skip when those are absent): boot to the prompt on all three models, BASIC `PRINT 6*7` =
42 through the controller buttons, KCS `.lod` codec and WAV round trip, monitor `L` loading the TOSEC Cross
Chase `.lod` to its title screen, BASIC SAVE/LIST recording with WAV, LOD and CSW playback on a fresh
machine, accelerated vs real-time loading to the same memory, frame rate and audio length (10 s at 60 Hz,
12 s at 50 Hz over 600 frames), the Superboard II DAC and Challenger 1P tone generator, savestate digest
replay on each model, keyboard layout and bindings, video border/aspect and the 1P colour RAM and
64-column modes, the RAM/BASIC/monitor settings, and the debug services, media slots and launcher info.
`[osk]` and `[allcores]` pass.

Checked by hand as well: the CLI dumped the three startup screens (the OSI `D/C/W/M ?` prompt and the UK101
menu, inside the 576 x 432 picture with its border), the Cross Chase title screen loaded through the
monitor, and a Challenger 1P colour-memory picture; 600-frame WAV dumps measure exactly 10.0 s on the two
60 Hz machines and 12.0 s on the 50 Hz UK101.

## Open items

- **Challenger 1P MF** (`c1pmf`): the OSI 470 single-sided floppy controller, its 6820 PIA and 6850 ACIA
  and the MF's drive are not implemented (MAME's own driver is marked not working).
- **Superboard II 610 board**: the optional PIAs at `C704-C70F` return open bus; no RS-232, printer or
  joystick.
- **Sound filter**: the Superboard II DAC's CR filter (43 ohm, 0.1 uF) is not modelled separately; its
  ~37 kHz corner is above the audio band.
- **Accelerated tape position**: after an accelerated load the tape deck's time is ahead of the CPU and
  the deck reports playing until the CPU catches up; stopping the tape clears it.
- **TOSEC media**: only the `.lod` set is local; there are no MAME software lists for these machines.
- **Keyboard layout** was reconstructed from MAME's matrix and legends; no local manual photograph was
  available to confirm the case row spacing.

## Decisions

- **RAM sizes**: MAME offers 4K/8K for the Superboard II and UK101 and 8K/20K for the 1P. The brief asks for
  4 KB to 32 KB, so 16K, 20K and 32K are also offered, filling the same contiguous map from `0000`.
- **Challenger 1P video mode**: MAME's `m_32` bit (630 control bit 0) selects 64 columns x 16 rows (8-dot
  glyphs with doubled scanlines), and bit 1 enables the colour RAM. This is implemented exactly as
  `osi_v.cpp` does; the brief's "64x32" is MAME's 64 x 16 doubled-scanline mode.
- **Video raster**: MAME has a tight 512 x 256 screen; a 576 x 288-signal raster (576 x 432, 4:3) is used
  with a 5.5% blank border so the machine sits inside the TV-style picture the brief and the frontend want.
- **Tone generator frequency**: writing `data` to `F7C0` makes `49152 / data` Hz, as MAME's
  `set_clock(49152 / data)` with the beep device's clock as the square-wave frequency.
- **DAC**: the four 180-ohm resistors into the 1 k resistor give five levels proportional to the number of
  high latch bits (not 16 binary levels), as MAME's discrete ladder computes.
- **Saved tapes**: `tape_output` chooses WAV or `.lod` for `written()`; both are tested loading back.
