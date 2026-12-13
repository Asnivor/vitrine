# Exidy Sorcerer core

**Status (2026-12-13): working for the monitor, the ROM-PAC and snapshots; the cassette interface reads real
recordings but the local MP3-sourced tape still fails its CRC; the disk unit is not implemented.**

The core id is `sorcerer`; the launcher's maker is Exidy. Tests are tagged `[sorcerer]` (and `[local]` where they
need the local firmware or media), in `src/cores/sorcerer/tests/sorcerer_tests.cpp`.

## The machines

- **Sorcerer** (1979): the Z80 at 2.106 MHz (a 12.638 MHz crystal / 6), 16K, 32K or 48K of RAM (48K by default),
  the 4K power-on monitor in two 2K ROMs at &E000, the 8K ROM-PAC cartridge slot at &C000, and the character
  generator's fixed 128 characters in a 1K ROM at &F800. The Sorcerer II differs only in its monitor ROM, so it is
  a second `model` value using the `sorcerer2_*` firmware. (Exidy's later 4 MHz production run is not modelled:
  the core runs at 2.106 MHz for both models.)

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

**Cassette.** The AY-3-1015 UART's data and status are the ports above. The cassette interface turns the FSK signal
into the UART's NRZ input (MAME's `cassette_tc`): a decoder tick every 110 CPU cycles (19,148 Hz), a short pulse
(a 1) or a long pulse (a 0) per baud, then the UART's receiver samples 16 clocks a bit, a low start bit, eight data
bits least significant first and the stop bit. The monitor and BASIC select 1200 baud and a motor by writing
&50 to port &FE; either motor bit starts the deck (with `auto_tape`), and clearing both lets it run down. While the
status port is polled and no byte is waiting, `accelerate_loaders` moves the tape on to the next received byte
(every bit is still decoded from the signal).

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

## References and licences

- **MAME's Exidy Sorcerer driver**, `src/mame/exidy/sorcerer.cpp`, `sorcerer.h`, `sorcerer_m.cpp`
  (GPL-2.0-or-later, copyright-holders Kevin Thacker and Robbbert): the memory map, the ports, the keyboard
  matrix, the cassette UART and motor control, the video timing constants and the snapshot format. Ported; see
  the notice in `src/cores/sorcerer/sorcerer.cpp`, `THIRD-PARTY-NOTICES.md` and
  `licenses/MAME-sorcerer-GPL-2.0-or-later.txt`.
- **MAME's `src/lib/formats/sorc_cas.cpp`** (BSD-3-Clause, copyright-holder Robbbert): the Kansas City cassette
  encoding's baud rates and pulse lengths.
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

The other Sorcerer II monitors in the local set (EXMON 1.2, DWMON 2.2A/C, DDMON, ADSMON, TVI-MON) are not declared
yet; see the open items.

## Controls

The keyboard's named controls keep the machine's legends: `Key Shift`, `Key Shift Lock`, `Key Control`, `Key
Graphic`, `Key Stop`, `Key Select`, `Key Skip`, `Key Space`, `Key Repeat`, `Key Clear`, `Key Line Feed`, `Key
Return`, `Key Underscore` (the rub-out key), `Key Semicolon`, `Key Colon`, `Key At`, `Key Minus`, `Key Caret`,
`Key Comma`, `Key Period`, `Key Slash`, `Key Left Bracket`, `Key Right Bracket`, `Key Backslash`, the digits and
letters, and the calculator pad `Key Pad 0`-`Key Pad 9`, `Key Pad Period`, `Key Pad Minus`, `Key Pad Plus`, `Key
Pad Star`, `Key Pad Slash`, `Key Pad Equals`. Transport controls: `Play Tape`, `Stop Tape`, `RTZ Tape`, `Next Tape
Block`, `Prev Tape Block`. Power: `Reset`, `Power`.

`default_bindings()` maps the PC keyboard (letters, digits and symbols to the keys with those legends; Shift, Ctrl,
CapsLock, Escape, Tab, Backspace, Return, the keypad, and Left Alt for GRAPHIC).

## Settings

Sync settings (fixed per instance): `model` (Sorcerer, SorcererII), `ram` (16, 32, 48; default 48), `auto_tape`,
`accelerate_loaders`, `printer`.

Cosmetic settings: `display` (Monitor/CRT or Clean), `phosphor` (Green or White), `volume` (the parallel-port DAC).

## Media

- **Tape** (`tape` slot): WAV, CSW, TZX, TAP. The deck is a `TapeDeck` at the CPU's clock; either motor bit plays
  it and the UART reads it. The transport controls work; `DriveLight` shows the tape.
- **ROM-PAC** (`rom` slot, `.bin`/`.rom`): an 8K image of &C000-&DFFF. Standard BASIC in the local TOSEC set is
  four 2K files; join them in order (the test does). Extended BASIC is a single 8K image. With a ROM-PAC in, the
  monitor's `PP` command jumps to it (BASIC's `READY`); the monitor's power-on check for the PAC runs only before
  media are inserted.
- **Snapshot** (`snapshot` slot, `.snp`, applied at once): MAME's format, for the TOSEC snapshots.

## Tests and results

`vitrine_tests.exe "[sorcerer]"`: **9 cases, 731 assertions, all pass** (2026-12-13).

- both models boot to the monitor's prompt (local firmware);
- the monitor answers `DU 0`, and Standard BASIC in a joined ROM-PAC answers `PRINT 6*7` (`42`);
- a run is deterministic and a savestate at frame 100 replays to the same digest;
- the local Fastgammon WAV is parsed into a tape block;
- BASIC's `CLOAD` turns the motor on, the deck plays and the UART receives the recording;
- the Galaxian `.snp` restores a picture and a program counter, and the state round-trips;
- Extended BASIC in an 8K ROM-PAC starts (`READY`);
- the CRT monitor locks and shows the prompt.

## Open items

- **The local tape's CRC.** CLOAD starts the motor, sets 1200 baud and decodes the recording, but BASIC reports
  `ERROR - TAPE CRC ERROR` after about 8.5 s. The recording is MP3-sourced with heavy hiss and a drifting level;
  decoding it with different slicer bands gives the same text but a handful of differing bytes, and its two copies
  on the tape differ in 10-15 bytes of graphics data. What is left: a proper FSK receiver (a band-pass/limiter or
  a PLL) and a retry/repair path, or a cleaner source recording. The core's interface (motor, baud, UART) is
  proven by the decode. Review (2026-12-13): a half-cycle histogram of the recording shows its leader at 2400 Hz (4-tick halves of the
  19.1 kHz sampler) and its data halves in clusters at 7-9, 10-12 and 17-19 ticks, where MAME's 1200-baud format
  makes 8 and 16 with a 1200 Hz idle tone. Band-pass filtering it (500 Hz-4 kHz) before the slicer still ends in the
  CRC error, and an offline decoder with fixed half-cycle splits (10-13 ticks) produced no readable bytes (it may
  itself be wrong: the core's own decode reads the header). A clean recording, or MAME's `.tape` bytes, would show
  whether the decoder or the recording is at fault. `[.sorcerertape]` runs the full CLOAD.
- A test that accelerated and real-time loads leave the same memory (blocked by the above).
- **The disk unit**: the Exidy video/disk unit's FD1793 at &28-&2B, its boot PROM at &BC00 and the Micropolis
  332,640-byte images are not implemented (the setting was removed rather than left dead).
- Sorcerer II monitor variants (EXMON 1.2, DWMON, DDMON, ADSMON, TVI-MON) as extra firmware dumps or models.
- The Word Processor as a ROM-PAC test; its image is 8,193 bytes (a header byte).
- The cassette's transmit side (SAVE to a recording), a second cassette deck, MAME's `.tape`/`.cas` cassette
  format, the RS232 port, and printer strobe/status detail.
- The video is drawn a scanline at a time from the screen RAM as it is at the line's start (no mid-line changes
  or snow); the CRT profile is a generic monochrome one, not measured from an Exidy monitor.
- No disk drive sounds (`DriveActivity`), as there is no disk unit yet.

## Decisions

- **No interrupts.** The machine has no periodic interrupt, so `FlagI` stays false; the monitor polls.
- **The ROM-PAC boots through the monitor's `PP` command**, because Vitrine inserts media after the core is
  created and the monitor's power-on PAC check has already run. The test types `PP`.
- **The WAV slicer is the core's own** because the shared reader's hysteresis cannot follow the local MP3-sourced
  recordings; the band is half the recent peak (fitted against Fastgammon, where it minimises the two copies'
  differences). Other formats use the shared reader.
- **The display defaults to the CRT monitor**, with a clean mode offered as a cosmetic setting.
- **The disk setting was removed** rather than exposing a switch that does nothing.
