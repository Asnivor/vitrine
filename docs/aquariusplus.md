<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Aquarius+

Core id `aquariusplus`: Frank van den Hoef's successor of 2023 to Mattel's Aquarius (which is the `aquarius` core), and
its smaller sister, the Aquarius+ Mini.

## 1. Status

Written 2026-12-25 with System V1.8 and plusBASIC 0.71p. The core's tests are in `src/cores/aquariusplus/tests/`, our
own ROM in `tests/roms/aquariusplus/`.

- **Models:** `standard`, with a Z80 of its own, a cartridge port and a cassette socket; `mini`, whose Z80 is inside the FPGA
  (it can run at 28.6 MHz) and which has neither.
- **Media:** SD cards (`.img`), read and written; loose programs (`.aqx`, `.baq`, `.bas`, `.bin`, `.caq`, `.rom`) or a
  zip, put on a card that starts them; cartridges (`.rom`, `.bin`); cassettes (`.caq`, `.wav`, `.csw`), saving too.
- **Controls:** a USB keyboard, two hand controllers (which are gamepads 1 and 2 as well), the mouse.
- **Seen to work:** Tetris, AQcadia, JetPac, The Valley, Bomb Catcher II, Astro Convoy, Doomsday Defender, the Inufuto
  games' menu, the bitmap, sprite and book demos, the PT3 player, CP/M 2.2 in 80 columns.

Open:

- No network files (`http:`, `tcp:`), Wi-Fi, other FPGA cores (`aqms`), MIDI, printer (port FE says there is none).
- The gamepad's sticks and triggers rest in the middle; the mouse has no wheel. The keys of a numeric pad and the right
  Alt's composed characters aren't there.
- How the cassette's input is turned over isn't in the sources: the FPGA inverts it, and tapes load only if the input stage
  before it does too. So it is taken that it does.
- Of the demos, Gauntlet stops at its own line 315 ("Illegal quantity"); it was written for plusBASIC 0.19.

## 2. Use

With nothing put in, press Return at "Press RETURN key to start". Vitrine does that itself when it starts a card or a tape.

| To do | Type |
|---|---|
| See what is on the card | `DIR` |
| Go to a folder | `CD "/games"` |
| Start a program | `RUN "tetris.aqx"` |
| Save one | `SAVE "name.baq"` |
| Load a tape | `CLOAD`, Return, Play, Return; then `RUN` |
| Save to one | `CSAVE "name"`, Return, Record, Return |
| Start CP/M | `CD "/cpm":RUN "gocpm.aqx"` on the project's card |

Ctrl+Esc resets the machine. On a Mini, Ctrl+U chooses the fastest speed. The project's own card is the folder
`EndUser/sdcard` of its repository.

## 3. The hardware

Time is counted in ticks of 14.31818 MHz, two of the picture's dots.

- **CPU:** a Z80 at 3.58 MHz, 7.16 MHz (port FB, bit 2), or on the Mini 28.6 MHz (bit 3). Interrupt mode 1's line comes
  from the picture.
- **Memory:** four banks of 16K, ports F0 to F3: bits 0 to 5 the page, bit 6 puts the Aquarius's screen at &3000 to
  &37FF of the bank, bit 7 makes it read only (not the last 2K when the screen is there). Pages 0 to 3 are the boot ROM
  of 256 bytes, 16 to 19 the cartridge, 20 the video RAM, 21 the characters, 32 to 63 the RAM of 512K.
- **Picture:** 640 by 480 at 59.94 Hz, each line twice, of which 640 by 400 is the picture and the rest border. Text of
  40 or 80 columns; a tile map of 64 by 32 that scrolls, a bitmap of 320 by 200 in two colours a cell, or one of
  160 by 200 in sixteen; 64 sprites; four palettes of sixteen out of 4096 colours. Ports E0 to EF. The first cell of the
  text is the border.
- **Interrupts:** the vertical blank (line 240) and a line of the program's choice, each cleared by writing its bit to EF.
- **Sound:** two AY-3-8910s at 1.79 MHz (A to the left, B in the middle, C to the right), an 8-bit converter at EC, and the
  Aquarius's speaker on FC, which is the cassette's output too.
- **ESP32:** at F4 and F5, a serial line of 3.58 Mbit/s. Its commands open, read, write and list files on the card and its
  own (`esp:`), and give the time, the mouse and the gamepads. An answer starts after about 0.1 ms; that is a guess.
- **Keys:** at FF as the Aquarius had them (now eight lines of eight), and at FA as typed characters.

The machine's start: the boot ROM loads `esp:boot.bin`, that loads `esp:sysrom.bin`, and that looks for a cartridge, then
for `autoexec` on the card. A file `system/plusbasic/_skipsplash` on the card leaves out the wait for a key.

## 4. Speed

In a build without optimisation, with other work going on, 3000 frames take 10.8 s on the standard machine (4.6 times real
time) and 25.9 s on a Mini at its fastest.

## 5. Firmware

| Id | File | Where |
|---|---|---|
| `aquariusplus.fpgarom` | the boot ROM, 256 bytes | shipped (`firmware/aquariusplus/`), MIT |
| `aquariusplus.romfs` | `romfs.bin`, 241,101 bytes | `System/rom_src/romfs.bin` of the project; not shipped: its BASIC is built on Microsoft's |

## 6. Sources

- [fvdhoef/aquarius-plus](https://github.com/fvdhoef/aquarius-plus) and [its wiki](https://github.com/fvdhoef/aquarius-plus/wiki).
- [plusBASIC](https://github.com/RevCurtisP/AquariusPlus), for how its BASIC is used.
