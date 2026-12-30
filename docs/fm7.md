<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Fujitsu FM-7 / FM-77AV

## Status

All four models reach BASIC, answer `PRINT 6*7`, draw a line and a
point, run *Space Warp* from cassette and reload a recorded program.
Disk tests cover *Xevious*, two-drive BASIC and an exported disk loaded
on a fresh FM-7, and the AV DOS boot path. The [work log](fm7-progress.md)
records the individual checks. Compatibility depends on the model and
boot switch.

| Sync setting `model` | System | Main CPU | Sound alongside the 1200 Hz speaker |
|---|---|---|---|
| fm7 (default) | FM-7, F-BASIC 3.00 | 2.016 MHz | AY PSG |
| fmnew7 | FM-NEW7, F-BASIC 3.02 | 2.016 MHz | AY PSG |
| fm77av | FM-77AV, initiate ROM and F-BASIC 3.02 | 2.016 MHz | YM2203 OPN including its SSG |
| fm8 | FM-8, MICRO 8 BASIC 1.0 | 1.2288 MHz | None |

The display 6809 runs at 2.016 MHz throughout. The optional FM-77AV40SX
is omitted. It needs additional memory, display modes and ROM banking.
There is no known plain FM-77 ROM set.

## Getting started

Choose `fm7` and leave `boot=basic` with drive 0 empty. At Ready, press
Caps Lock for uppercase commands. Enter maps to RETURN, Shift with the
apostrophe key types an asterisk, Shift with 2 types a double quote,
and Shift with 8 or 9 types parentheses. Try these lines.

```basic
PRINT 6*7
LINE(10,190)-(530,150),PSET,2
PSET(310,180)
```

Left Alt holds GRAPH, Right Alt toggles KANA, End is BREAK and F1 to F10
are PF1 to PF10. CAPS and KANA have lamps. The on-screen keyboard also
has the editing cluster and numeric pad. The AV has two six-contact
joysticks on the YM2203 ports. The earlier AY ports are disconnected
in MAME. Reset and Power are separate buttons.

| Slot | Media | Use |
|---|---|---|
| 0 | T77, WAV, CSW | Cassette with ROM motor control. Try `RUN "CAS0:"` for a BASIC game. |
| 1 | D77, D88, TD0 | Drive 0, the boot drive |
| 2 | D77, D88, TD0 | Drive 1, the second 5.25-inch drive |

**Tape recording.** Insert a blank tape, enter `10 PRINT 6*7`, press
Record Tape and type `SAVE "CAS0:X"`. Wait for Ready. Export as CSW,
insert the recording, type `NEW`, `LOAD "CAS0:X"` and then `RUN`.
The tape advances in real time. T77 begins with the 16 ASCII bytes
`XM7 TAPE IMAGE 0`. Each following big-endian word gives the signal level
in bit 15 and its duration in 1/110250 second units in the lower 15 bits.
Zero durations are skipped. The reader carries fractional deck clocks
between periods. It preserves long gaps and presents one recording.

**Disk boot.** Insert media before power-on. The FM-7 BASIC boot ROM
itself searches drive 0. Use `boot=basic` for the V3.0L10 System Disk.
Answer 2 at the drive question and press Return at the file question.
With a writable formatted disk in drive 1, save a program with
`SAVE "1:TEST42"` and reload it with `LOAD "1:TEST42"`.
Use `boot=dos` for *1942*, *Xevious* or the FM-77AV V3.3L11 System Disk.
D77 is a D88 sector image. A file of several disks, one after another, gives each as an entry of the drive's queue.
Both use the shared MFM and flux disk path,
with D88 export. TD0 uses the common reader and D88 for export.

## Firmware

Local MAME split sets under `firmware/fm7/`, verified with `sha1sum`.
Matching uses SHA-1. Each model needs its interpreter, display ROM and
selected boot ROM. The NEW7 shares BASIC boot and monitor C with the FM-7.
The AV uses initiate, A, B, C and the character generator. Its
`fm77av_fbasic30.rom` matches the NEW7 interpreter below. Kanji is
optional. No firmware or software is bundled.

| Example filename | Use | SHA-1 |
|---|---|---|
| fm7_fbasic300.rom | FM-7 F-BASIC 3.00 | `d7e3603b0a2442c7632dad45f9704d9ad71968f5` |
| fmnew7_fbasic302.rom | FM-NEW7 and FM-77AV F-BASIC 3.02 | `8d5f0cfe7e0d39bf2ab7e4c798a13004769c28b2` |
| fm7_boot_bas.rom | BASIC boot | `53b63a301cba7e3030e79c59a4d4291eab6e64b0` |
| fm7_boot_dos_a.rom | FM-7 DOS boot | `616c17155f84fb0e3731a31ef0eb0cbb664a5600` |
| fmnew7_boot_dos.rom | FM-NEW7 DOS boot | `037e5881bd3fed472a210ee894a6446965a8d2ef` |
| fm7_subsys_c.rom | Display monitor C | `50b7283db6fe1342c6063fc94046283f4feddc1c` |
| fm7_kanji.rom | Level 1 kanji | `bf52d22b119d54410dad4949b0687bb0edf3e143` |
| fm77av_initiate.rom | FM-77AV initiate | `b65987e98a9564a82c85eadb86f0204eee5a5c93` |
| fm77av_subsys_a.rom | FM-77AV monitor A | `038cb0b42aee9e933b20fccd6f19942e2f476c83` |
| fm77av_subsys_b.rom | FM-77AV monitor B | `0305bdd44e7d9b7b6a17675aff0a3330a08d21a8` |
| fm77av_subsyscg.rom | FM-77AV character generator | `8ab466b1546d023ba54987790a79e9815d2b7bb2` |
| fm8_fbasic10.rom | FM-8 F-BASIC 1.0 | `f3fa8a6adb07224ad2a1def77d5dae9662de0867` |
| fm8_subsys_8.rom | FM-8 monitor | `9c52052087bf3a41b83d437a51d89b9fcfec2515` |
| fm8_bootbas8.rom | FM-8 BASIC boot | `fee6fb9c52d22dd7108c68d08c74e2f3ebcb9e4d` |
| fm8_bootdos8.rom | FM-8 DOS boot | `966538fa92c32fc15034576dc480cfa4a339384d` |

The supplied MAME source now lists a combined 2 KiB FM-7/NEW7 boot chip
and full 32 KiB NEW7 chips. The local split sets have individual boot
banks and just the accessible 31 KiB of BASIC. The declarations match
these files. MAME flags several partial dumps as BAD_DUMP.

## Buses and timing

| Main address (hex) | Mapping |
|---|---|
| 0000–7FFF | RAM. AV initiate overlays reads at 6000–7FFF on reset. |
| 8000–FBFF | BASIC or RAM. Writes reach underlying RAM. |
| FC00–FC7F | Fixed work RAM |
| FC80–FCFF | Display command buffer, accessible while HALT is asserted |
| FD00–FDFF | I/O |
| FE00–FFDF | Selected boot ROM, or AV boot RAM with write enable |
| FFE0–FFFF | RAM and vectors. Initiate supplies the AV vectors while enabled. |

AV MMR has eight sets of sixteen 4 KiB bank numbers. Physical banks
00–0F and 20–2F hold extra RAM, 10–1F access the display bus and 30–3F
map the normal main space. The 7C00–7FFF window can select extended RAM
in 256-byte steps.

| Port (hex) | Function |
|---|---|
| FD00–01 | Nine-bit key code and speed. Write FD00 for tape level and motor. |
| FD02–04 | Cassette input, IRQ mask, active-low causes, beeper control, attention and BREAK |
| FD05 | Display BUSY, HALT and CANCEL |
| FD0B, FD0D–10 | AV boot switch, PSG function and data, BASIC and initiate overlays |
| FD12–13 | AV width, blanking, sync and monitor bank |
| FD15–17 | AV OPN function, data and IRQ |
| FD18–1F | MB8877 command/status, track, sector, data, side, drive/motor, density stub, INTRQ and DRQ |
| FD20–23 | Kanji word address and two data bytes |
| FD30–34 | AV 12-bit pen index and blue, red, green intensities |
| FD37–3F | CPU/display plane masks and eight digital pens |
| FD80–93 | AV bank registers, segment, window and mapping mode |

The display CPU sees blue, red and green 16 KiB planes at 0000–BFFF,
console RAM at C000, work RAM at D000 and shared RAM at D380. D400–04
read the key latch, acknowledge CANCEL, trigger a timed beep and request
attention. D408 controls the CRT, D40A acknowledges BUSY and D40E–0F
scroll the display. The AV adds D410–2B for logical operations, compare,
tiles and lines, D430 for page, font and NMI control, D431–32 for the
encoder and D500–D7FF RAM. D800–FFFF holds the font and monitor.

The display ROM draws text into pixels. Digital mode is 640 × 200.
In 320 × 200 mode both pages supply twelve planes for 4096 palette
entries. CrtMonitor receives a line at a time with a black surround
and the frontend uses the CM8833 RGB bezel. MAME's 16.128 MHz pixel
clock, 1024 dots and 262 lines give 15750/262 Hz. Each frame spans
33536 display CPU clocks. The main timer period is 2.0345 ms and the
display NMI period is 20 ms. A key raises main IRQ when enabled and
display FIRQ otherwise. BREAK and attention use main FIRQ.

The beeper, AY and YM2203 use StereoSynth. The AY and OPN clock is
1.2288 MHz. On the AV the mixer timestamps are in OPN clocks, carrying
the remainder across frames. A 600-frame *Xevious* WAV contained
479085 stereo samples at 48 kHz, or 9.98094 seconds.

## Decisions and limitations

* The shared 6809 counts bus accesses per instruction. Each processor
  starts its next instruction when those cycles have elapsed. Accesses
  inside an instruction are grouped. There is no measured VRAM contention.
  Like MAME, D409 does not gate the RAM. Line writes are immediate with
  an estimated busy interval. Palette nibbles expand to the full 0–255.
* The disk controller (the shared `Wd1772` as a WD1793, at the drive's own speed) takes the CPU-visible command and data bytes directly,
  matching MAME's fdc_w and the ROM. Inverting them again would turn the
  ROM's 80 read into 7F. Only double density is wired. V3.0L10 needs the BASIC
  boot path at 0100. The DOS ROM enters at 0300 instead.
* The keyboard MCU is undumped. Input is sampled once per frame with
  approximate repeat timing. The AV supports character and make/break
  codes. Simultaneous transitions may collapse to one code. The RTC is
  a latch. Printer, digitiser, brightness and alternate keyboard modes
  are incomplete. The ROM samples cassette edges directly. No polling
  loop has been validated for safe acceleration.
* System Bus and Sub Bus support inspection. Registers prefixed with
  `Sub ` refer to the display CPU. Disassembly at 10000–1FFFF selects
  its bus. Tracing, stepping and watchpoints follow the main CPU.
* Checked TOSEC pictures include *Space Warp*, *1942*, *Xevious* and AV
  *Dragon Buster*. *Tetris* (BPS, 1988) is an FM77AV program,
  though its disk is filed under the FM-7: it clears memory banks 10h and up through FD85h, and on an FM-7, which has
  no banks, that wipes the code it has just loaded. On the FM77AV model it plays.
  Full playthroughs, TD0 boot and the FM-8 disk path remain unverified.
  IMD is outside this implementation.

## References and tests

MAME's Fujitsu fm7.cpp, fm7.h, fm7_v.cpp and fm7_cas.cpp by Barry
Rodewald are BSD-3-Clause. See [notices](../THIRD-PARTY-NOTICES.md).
The local software lists and ROM and media observations informed the
boot checks. Run `vitrine_tests "[fm7]"` for bus, drawing, T77, keyboard,
audio, saved-state and media tests. Local cases skip without their files.
The [progress log](fm7-progress.md) records build and regression results.

## Open items

In the issue tracker, under [`core: fm7`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+fm7%22).
