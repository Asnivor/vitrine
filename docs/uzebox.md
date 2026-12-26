<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Uzebox (`uzebox`)

**Status.** The console runs games directly from flash. Colour, PWM sound, two SNES pads,
EEPROM and a standard-capacity SD card work in the cases below. The original test ROM
and the game tests pass on MSVC. Ten of the 105 local titles were tried. This is a
test of the kernel timings in those programs, not a certification of every AVR peripheral.

Alec Bourque's open-source games console of 2008 uses an Atmel ATmega644 clocked at
28,636,360 Hz, eight times the NTSC colour burst. The game includes its own kernel.
It has to make every sync pulse, dot and sound sample itself. The AD725 converts the
resulting RGB to NTSC. There is no system firmware to install or boot menu. The screen
is black with no game.

## Loading and controls

Slot 0 (`game`) takes a version 1 ATmega644 UZE package with its 512-byte header, a raw
binary of up to 64 KiB, or Intel HEX with 16-bit data addresses and EOF records. Insertion
powers on at zero. Slot 1 (`sd`) takes a sector image (`.img`). Put the FAT16 filesystem
and the game's files on it. The game reads sectors and interprets the filesystem.
The socket does not start programs independently. There is no firmware declaration.
The ROM test harness supplies its own game under the private key `uzebox.test`.

| Control | Player 1 keyboard |
|---|---|
| Directions | Arrows |
| B, A, Y, X | Z, X, A, S |
| L, R | Q, W |
| Start, Select | Return, right Shift |

Pad 1 and Pad 2 have the corresponding controls by position. PA2 latches a snapshot,
PA0 and PA1 carry active-low data, and PA3 advances to the next bit after the low
sampling interval. Reading PINA counts as polling. Power and Reset are separate controls.
Volume is cosmetic and defaults to 50.

## Timing and decisions

- The shared AVR uses a 15-bit word index and two-byte return addresses. SRAM runs from
  0100 to 10FF, after the register file and I/O. The 2 KiB EEPROM starts erased on game
  insertion and survives resets and states. No sidecar file is written. System Bus is
  the instruction bus for the disassembler. Data Bus includes registers and SRAM.
- The decoder is shared by execution and disassembly. It is indexed by the fetched word,
  so it needs no per-game rebuild on restore. Timer deadlines skip directly to the
  next sticky flag. Timer 1 CTC clears after OCR1A, giving 1,820 clocks for 1,819.
  Interrupts enter at instruction boundaries. Entry takes four clocks, with four more
  when waking from idle. The instruction following SEI or RETI runs first. uzem
  delays the compare flag a clock and charges three clocks on entry. Here the flag
  is available on counter clear and entry takes four. A pending request near a
  multi-clock instruction boundary is a useful place for further hardware comparison.
- The raster uses the rising edge of PB0 and finds the field by half-line pulses
  910 clocks apart. The horizontal window starts 168 clocks after sync. Each change
  of PORTC or DDRC finishes the run of identical samples up to that clock. Red is
  bits 0–2, green 3–5, blue 6–7. A complete field is displayed together to avoid a
  split between host frames. The buffer keeps 1,440 by 240 samples for even widths
  at all pixel rates, displayed at 4:3. The local uzem draws 720 by 224, taking
  every second clock. Here eight additional lines are retained on each side vertically.
  The board needs the half-line sequence and variable pulse lengths, so it handles
  sync directly. Composite artefacts and colour bleed aren't simulated.
- A frame is 262 whole lines or 476,840 clocks. That is about 60.05 Hz. Nominal NTSC
  59.94 assumes 262.5 lines. OCR2A writes with timer 2 running feed timestamped changes
  to StereoSynth. The kernel normally supplies one sample per line. A 600-frame
  PNG/WAV run on MegaTris produced 600 frames without drops or duplicates and
  479,564 stereo sample frames at 48 kHz (9.991 seconds).
- SD uses SPI on PB5–7 with PD6 active low. uzem accepts CMD1 and byte addresses,
  unlike the shared SDHC card. The board uses ImageFileSlot and DiskImage with
  its own command handling, including single and multiple reads and writes.
- The watchdog uses uzem's 457,142-clock base interval. A saved deterministic
  generator supplies its RC phase. EEPROM reads and writes stall for four clocks
  as in uzem. The USART and ADC hold register values only.

## Tests and measurements

`python tests/roms/uzebox/uzebox.py` builds our own cartridge without an AVR assembler.
It checks carry and half carry and a timer 1 period, writes `ADD OK` and `TIMER OK` into RAM,
and generates 18 equalising and broad half-line pulses followed by 253 whole lines.
The final white bar goes black with Start. A square wave goes through OCR2A.
`vitrine-cli test-rom tests/roms/uzebox --pictures build/uzcheck` passed after review and
pinning with `--update`.

The MSVC debug CLI measured 32 fps without dumping on MegaTris. With only the board,
SD and AVR execution files compiled with /O2 /Ob2 in the same debug host it measured
142 fps. Both gave run digest `63e2d9bbed7b86b5`. The temporary optimisation settings
were removed. A packaged release was not built.

```
vitrine-cli run --core uzebox --media 0=tests/data/local/modern/uzebox/megatris/megatris.bin --frames 600 --firmware-dir tests/data/local/firmware
```

The tests check the ROM's exact bar colours and steady rows, the pad, invalid images,
a HEX program, real games, a sector read, EEPROM and replay. The local games are from
`tests/data/local/modern/uzebox`. Sound below means non-silent samples in the first
180 frames, including startup. It does not establish that a whole soundtrack plays.

| Set | Observed picture and controls | Sound |
|---|---|---|
| megatris | Starfield, logo and menu. Start reaches the wells and falling pieces. EEPROM begins 5A 55. Replay with Right matches. | Yes |
| arkanoid | Opening text, stars and detailed blue spacecraft | Yes |
| bcdash | Animated B.C. Dash lettering, water and scenery | Silent in opening sample |
| 2048 | Scores and title. Start opens the grid with tiles 2 and 4. EEPROM begins 5A 55. | Yes |
| airhockey | Red title and player selection | Yes |
| atomix | Logo and numbered level menu with preview | Yes |
| smariod | Super Mario demo, scrolling playfield, sprites and status strip | Yes |
| blockboy | Packaged UZE, initially two colours, animated logo at frame 300 | Silent in opening sample |
| videod | White panel without the required SD video data. MAME lists it as unsupported. Playback unverified. | Yes |
| sdcardd | MAME lists it as unsupported. With a scratch FAT16 card, INIT GOOD, FIRST READ GOOD and sector zero showing the UZETEST marker. | Not checked |

### MSVC debug checks

Both `ninja-wt.cmd cx-uzebox vitrine_tests` and `ninja-wt.cmd cx-uzebox vitrine_cli`
completed with exit 0. Frames 180 and 600 of the final MegaTris PNG dump have identical
SHA-256 digests. The separate Start probe reached the playfield.

| Filter | Cases | Assertions | Exit |
|---|---:|---:|---:|
| `[avr8]` | 10 | 930 | 0 |
| `[uzebox]` | 4 | 116 | 0 |
| `[allcores]` | 3 | 27,425 | 0 |
| `[starts]` | 1 | 153,940 | 0 |
| `[media]` | aborted in PC-6001 tape handling | | 1 |
| Other media cases, excluding the KCM/P6T and truncated tape tests | 237 | 15,438 | 0 |

The two tape tests trigger MSVC's incompatible span iterator assertion in the existing
NEC reader. The media checks for slot extensions and unknown binaries both pass.
The registry recognises UZE by signature. BIN, HEX and IMG already have generic entries.

## Sources and open items

The main reference was the local Uzebox project's uzem, especially
`tools/uzem/avr8.cpp` (MIT, see `licenses/Uzem-MIT.txt`) and the UZE layout in
`uzerom.h`. The kernel sources were consulted for port usage and timing only.
The MAME software list (CC0) provides the local names and support notes. The MAME
driver is marked not working and lacks audio. No MAME or kernel code was imported.

The [AVR notes](../src/devices/cpu/avr8/README.md) list peripheral limits. SD write
paths still need game coverage. UZE validation checks the target and length, not the
packaged CRC. The SNES mouse, add-ons, bootloader and PAL variant are absent.
The main session will supply the launcher photograph as network use was excluded.
