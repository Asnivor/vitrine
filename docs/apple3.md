# Apple III

Core id `apple3`: Apple's business machine of 1980 and the III Plus of 1983.

## 1. Status

Works (2026-12-24): SOS, Business BASIC, Pascal, COBOL, the utilities, Apple's demonstrations, games in colour, and
Apple's own Confidence Program. It runs at four to eight times real time.

- **Models.** Apple III and III Plus, with 128K, 256K or 512K.
- **Picture.** 40 columns in colour, 80 columns, four graphics modes, characters in RAM, smooth scrolling.
- **Disk.** The controller on the board and up to four drives: DSK, DO, PO, NIB and WOZ, read and written.
- **Clock chip, two joysticks, bell, speaker and 6-bit converter.**
- **Apple II emulation**, from Apple's own disk.
- **Services.** Memory domains, registers, disassembler, tracer and hooks, on-screen keyboard, disk panel and lights.

## 2. The hardware as emulated

- **Clock.** Time is counted in cells of the 1 MHz clock: 65 a line, 262 lines, 59.92 Hz. A cell is fourteen of the
  14.318 MHz crystal's clocks, the last of a line sixteen.
- **The 6502's speed.** Two cycles a cell. One cycle a cell:
  - while the picture's 40 cells of a line are read, unless the picture is off;
  - in the nine cells that refresh the memory;
  - when a device is accessed: that takes a whole cell, and waits for the next if it would begin in the middle;
  - always, when the environment register says 1 MHz.
- **Memory.** Banks of 32K. The last is always there at `0000` to `1FFF` and `A000` to `FFFF`; one of the others is at
  `2000` to `9FFF`.
  - The zero page can be any page, and the stack the one beside it.
  - A pointer in the pages `18` to `1F` has a third byte, the X byte, 0C00 away. With its top bit set, the access through
    the pointer sees two whole banks and no devices.
- **Environment register** (`FFDF`): speed, devices, picture, RESET key, write protection of `C000` to `FFFF`, the
  stack's place, the ROM.
- **Characters** are loaded in the vertical blank, eight at a time, from the unused bytes of the text pages.
- **Keyboard.** Alone, RESET is an interrupt; with CONTROL it resets. ALPHA LOCK starts pressed. A held key repeats ten
  times a second, thirty with the solid Apple key.
- **Joysticks.** The converter charges and then runs down at a steady rate; the program counts how long.
- **Bell.** Any access to `C040`: 1 kHz for a tenth of a second.
- **Clock chip.** It has no year. SOS keeps the year's two digits in the chip's memory, at 0E and 0F, and finds there the
  year of `rtc_start`.
- **Serial port.** The 6551 is there with nothing plugged in. The four slots are empty.
- **Apple II emulation.** The disk's program clears bit 6 of the bank register, and the VIAs are gone until a reset. The
  picture is then the Apple II core's, with the Apple III's characters.

## 3. Loading software by hand

Put the disk in **Disk drive (built in)** and switch on. If the machine already says `RETRY`, press a key or RESET with
CONTROL. SOS disks start by themselves. For Apple II disks, start the Apple II emulation disk first, choose the slots'
settings, then change the disk and press Return.

Many images of SOS disks are in files named for the other sector order (`.dsk` for `.po`, or the reverse). Where the
volume's directory lies in the file settles it, so either name works.

A disk that says `FILE 'SOS.KERNEL' NOT FOUND` holds data or programs only: start another first, then insert it.

## 4. Settings

| Setting | Values | Meaning |
|---|---|---|
| `model` | **apple3**, apple3plus | The Plus has an Apple IIe's keys, with DELETE |
| `ram` | 128, **256**, 512 | |
| `drives` | 1, **2**, 3, 4 | One is built in |
| `clock` | **on**, off | The MM58167, which Apple left out of most Apple IIIs |
| `rtc_start` | 1984-01-24 10:00:00 | The date and time at power-on |
| `monitor` | **colour**, green, white, amber | One phosphor shows the colours as sixteen shades |

The preset `apple3-1980` is the machine as first sold: 128K, one drive, no clock.

## 5. Controls

`Key ...` and `Keypad ...` carry the keyboard's legends. On the host: Left Alt is the open Apple, Right Alt the solid one,
End RESET, CapsLock ALPHA LOCK. `P1` and `P2` have two axes, four directions and two buttons each.

## 6. Firmware

In [firmware.md](firmware.md); local only. `apple3.rom` is needed. Without the sequencer PROM the disk controller uses an
approximation; the PROM is the one the Apple II core uses.

## 7. References

- MAME `src/mame/apple/apple3.cpp`, `apple3_m.cpp`, `apple3_v.cpp` (Nathan Woods, R. Belmont), BSD-3-Clause: ported,
  see `THIRD-PARTY-NOTICES.md`.
- *Apple III Service Reference Manual* and *SOS Reference Manual*: the registers and the X byte.
- Photographs on Wikimedia Commons: the keyboards' rows and legends.

## 8. Tests

`[apple3]`, in `src/cores/apple3/tests`, `src/devices/rtc/mm58167/tests` and the Disk II's: banks, X bytes, keyboard codes,
the converter, the ROM's own tests at each memory size, the Confidence Program's, Business BASIC with a typed line and a
catalogue, seven disks that start, an Apple II's DOS 3.3 in the emulation, a program saved to a disk and run from it on a
second machine, and states.

Without anyone's firmware: `tests/roms/apple3`, our own ROM. It tests the RAM and every bank, the X byte, all sixteen settings of
the picture, the smooth scrolling, the speeds, a VIA's timer, the clock chip, the three kinds of sound and every key. It doesn't
use the disk drives.

By hand, with pictures (2026-12-24):

| Software | Result |
|---|---|
| Confidence Program 1.1 | Memory test, and all ten video test screens. Its checks of the drives, the VIAs and the serial chip pass |
| System Utilities 1.1, 1.2, 1.3 | Menu. The screen is off for half a minute while they load |
| Business BASIC 1.1, 1.23 | Prompt and catalogue |
| Pascal 1.0, 1.1; COBOL 1.0 | Command line |
| Software Revision Utility, BOS, Mail List Manager, Apple Speller III, The Card Machine | Start |
| System Demonstrations 1.2 | Charts in colour |
| Sandman, Atomic Defense, Apple Chomp, Tic-Tac-Toe | Start; Sandman in 128K too, and the sound of the first two was measured |
| Emulation disk with DOS 3.3, and with Choplifter | DOS's catalogue; the game's demonstration in colour |
| System Demonstrations 1.1 | `SYSTEM FAILURE = $06`: protected, see section 10 |

## 9. Decisions

- **MAME's code for Control and 6** is a slip in its table, and isn't followed.
- **DELETE** on the III Plus gives `7F`.
- **80 columns** are white on the colour monitor; MAME has them green.
- **One phosphor** shows the sixteen colours as shades in the order of their numbers, as the machine's own grey scale
  does.
- **The sixteen colours** are the same in text and graphics. MAME has a second set for the text, with other shades of
  magenta, pink, yellow and aqua and the two greys exchanged; the video circuit has one set of four colour lines for
  both, so Vitrine has one set of colours. That is reasoned, not measured on a machine.
- **The 6551** has 00 in its command register after a programmed reset, because the Confidence Program tests for it.
- **Smooth scrolling** moves the graphics only, as in MAME.
- **The clock chip** is fitted by default, because the software shows dates with it.

## 10. Open

- About a third of the 190 local SOS disks have been started by hand; the rest have not.
- **Protected disks.** SOS 1.1 can decrypt a program with the volume numbers that the original disk has in the sector
  headers of eight tracks. A sector image doesn't hold them, so System Demonstrations 1.1 needs a WOZ.
- **The local `Apple II Emulation Mode (19xx)(-)`** has blank sectors where five pages of the Apple II's ROM belong: its menu
  comes, but DOS doesn't start. The Washington Apple Pi's copy, `[3EMM-01]`, is whole.
- **Hard disk.** The Lisa's branch has a shared `ProfileDrive`, whose lines and exchange (CMD, strobe, busy, 55) are the
  Apple III's too. Its times are counts of the machine's clock, which suits this core. Missing for the Apple III:
  - the interface card in a slot, with its registers and interrupt. Their description hasn't been found; SOS's own
    `.PROFILE` driver, on the local System Utilities disks, shows how it uses them;
  - slots at all: `C090` to `C0CF`, `C100` to `C4FF` and `C800` to `CFFF` answer FF now;
  - images of 512 bytes a block. `ProfileImage` takes only those with the Lisa's 20 tag bytes, and gives the tags first,
    where an Apple III expects the data first;
  - starting from it: `soshdboot.bin`, a ROM of today, does that, and isn't declared as firmware.
- **The three local PLASMA hard disks** are CHD files with 512-byte sectors, made for MAME: reading them needs the
  shared CHD reader, and it isn't known for which card they were made.
- **Joysticks in the Apple II emulation**, which reads them at `C064` and `C070`.
- **Slot cards**, a printer, and anything on the serial port.
