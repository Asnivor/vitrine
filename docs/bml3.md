# Hitachi Basic Master Level 3

Core id `bml3`: the MB-6892 or Mark 5 of 1983, the last of the line that brought the first home computer with a 6809 in
1980.

## 1. Status

Written (2026-12-24); its first build is asked for. What a Python model of the machine showed before is in section 7.
- **Processor.** The 6809 at 1.008 MHz.
- **Picture.** 40 or 80 characters a row, up to 640x200 dots, eight colours; 400 lines interlaced.
- **Sound.** The one-bit speaker.
- **Memory.** 64K, with the switches between RAM and ROM.
- **Cassette.** 600 and 1200 baud through the ACIA: `.l3` files, WAV, CSW, and recording.
- **Disks.** The MP-1802 interface with its ROM and two drives of 320K.
- **Kanji.** The MP-9740's ROM, if it is there.
- **Services.** Memory domains, registers, disassembler, tracer and hooks, on-screen keyboard, tape and disk panels.

## 2. The machine

| `model` | Year | |
|---|---|---|
| `mb6892` | 1983 | Level 3 Mark 5 |

The MB-6890 (1980) and the MB-6891 (Mark 2, 1982) aren't offered. MAME knows the MB-6890's ROM (`l3bas.rom`, 24K, SHA-1
`a8fd6b29...`), but there is no copy of it here; the MB-6891's isn't known to be preserved.

## 3. The hardware as emulated

- **Clock.** 32.256 MHz divided by 32; 64 cycles a line, 262 and a half lines a field.
- **Picture.** An HD46505. Beside each byte of the picture's 16K lies a colour, which is written with the byte from the
  register at &FFD8, and read back into it unless bit 7 says to leave it.
- **Keyboard.** A counter looks at one key every two lines and stops at one that is pressed. The place of each key in its
  count comes from the ROM's table, with the legends as on a JIS keyboard.
- **ROMs.** Three of 8K from &A000. The PIA's port A and the registers at &FFE8 to &FFEA take them away or put RAM under
  them. The MP-1802's ROM lies over the last 2K and the vectors.
- **Disk interface.** Fujitsu's MB8866, which is a WD1791 with inverted data. Its INTRQ is read inverted at bit 6 in MAME
  and at bit 0 in Sasaji's notes; the core gives it at both.

## 4. Firmware

All local only; the ids, sizes and SHA-1s are in [firmware.md](firmware.md). The character ROM's file was drawn by hand
from the screen for MAME, and MAME marks the kanji ROM as a bad dump.

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `disk` | sync | `mp1802` | The disk interface, if its ROM is there. With it the machine takes a second longer to start |
| `columns` | sync | `40` | The MODE switch at the start: 40 or 80 |
| `interlace` | sync | off | The MODE switch's other choice: 400 lines in two fields |
| `accelerate` | sync | on | A playing tape goes on to the next byte as soon as the program looks for it |
| `volume` | cosmetic | 75 | |

## 6. Media

| Slot | Files |
|---|---|
| Tape | `.l3`, `.wav`, `.csw` |
| Disk 1 and 2 | `.d88`, `.88d`, `.d77` and any image of sectors or tracks, 40 tracks of 16 sectors on two sides |

- **A disk** starts by itself when it is in drive 1 as the machine is switched on.
- **A tape**: `LOAD`, RETURN and Play, then `RUN`; for machine code `LOADM` and `EXEC`.

## 7. Checked with

A Python model with the same devices, run on the real ROMs before the core was written: it starts with 40 and 80
columns, every key gives its character, a game loads from its `.l3`, and these disks start: Disk BASIC's utilities, HI-Writer,
the Japanese Word Processor, Insect Hunter, Submarine Treasures Pick Up, Tetris and FCG6890. The core's tests start the machine
with and without the interface, load Ascend (TOSEC, `.l3`), write a tape and read it back, start Insect Hunter, and save
and load a program with Disk BASIC.

## 8. Not done

- **The MP-1805** interface for 3-inch disks with its MC6843, the PSG card and the clock card. No program is known here
  that needs one of them.
- **The RS-232C** has nobody at the other end, and there is no printer or light pen.

## 9. References

- Sasaji's notes on the MB-6892. Only his documents were read, not his programs' sources.
- MAME `src/mame/hitachi/bml3.cpp` and `src/devices/bus/bml3` (GPL-2.0 or later, Angelo Salese, Jonathan Edwards,
  Christopher Edwards, Robbbert): facts. No code was taken.
