# Mitsubishi MULTI 8

Core id `multi8`: Mitsubishi's home computer of 1983 (MP-8081), with M-BASIC 80 in its ROM.

**No program of its own time has been tested**, because none was found: section 8 lists what is known to be dumped.
What runs here was written for the real machine from 2018 to 2021.

## 1. Status

Built (2026-12-23):
- **Picture.** 640 x 200 dots in eight colours, with 80 or 40 columns of text on a plane of its own over them.
- **Sound.** An AY-3-8912 and the bell.
- **Tape.** `.cas` and `.cmt` files as the machine's own signal, WAV and CSW; recording. Loads are accelerated by
  default.
- **Kanji ROM**, optional; **printer**.
- **Services.** Memory domains, registers, Z80 disassembler, tracer and hooks, on-screen keyboard, tape panel.

## 2. The machine

One model, with 64K of RAM, 64K for the picture and 32K of ROM.

## 3. The hardware as emulated

- **Clock.** The Z80A at 3.9936 MHz: the ROM's timer counts give exactly 1 kHz, 9600 Hz and 19200 Hz at half of that.
  The dots at 14.31818 MHz, which is assumed: 112 characters and 260 lines by the ROM's own registers, 61.46 Hz.
- **Memory.** ROM or RAM at &0000. At &8000, RAM or the picture's four planes: those selected are ANDed for a read, and
  all are written.
- **Interrupts.** An 8259 set up as an 8080's. It puts a `CALL` on the bus, which the Z80 takes in mode 0: to &F000 and
  eight bytes on for each input. The 1 kHz timer plays music, the 1 Hz one keeps the time.
- **Text.** Eight rows a character; colour, blinking, reverse and hidden by the attributes. Lit dots go over the
  graphics.
- **Keyboard.** A microcontroller sends characters. Its program isn't dumped, so what it does is the ROM's side of the
  conversation: no key repeats by itself, and CAP LOCK, GRAPH and カナ are taken to be locks.
- **Cassette.** A 1 is waves of 2400 Hz and a 0 of 1200 Hz, at 600 baud or 1200. An 8251 without a clock from the tape
  reads them.
- **Guesses.** The bell's tone (2400 Hz) and how fast text blinks.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md). MAME marks the character and kanji ROMs' dumps as bad; no fault was seen in the characters.

## 5. Controls

"Key ..." buttons carry the keyboard's legends; F1 to F5 are the host's. The machine has no joystick. Then the tape's
six buttons, `Reset` and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `multi8` | |
| `accelerate` | sync | on | Runs the tape on while a loader waits for it |
| `volume`, `bell_volume` | cosmetic | 75, 50 | |

## 7. Media

| Slot | Files |
|---|---|
| Tape | `.cas`, `.cmt`, `.wav`, `.csw` |

A `.cas` or `.cmt` file is the bytes on the tape, laid out as a PC-8801's: BASIC's start with ten `D3` and a name, the
monitor's with `3A` and an address.

| Kind | Type |
|---|---|
| BASIC | `CLOAD"NAME"` with the file's own name, Play, then `RUN` |
| Machine code (Ruptus) | `MON`, `R`, Play, then `G8000`, the address the file starts with |
| A loader and its program (Cross Chase) | `MON`, `R`, Play, then Ctrl+B and `DEFUSR=&HC000:MOTOR:A=USR(0)` |

Vitrine types this itself, by what is in the file; for a recording (`.wav`, `.csw`), which doesn't say, you type it.

## 8. Checked with

| Program | Result |
|---|---|
| Ruptus (Inufuto, 2021) | Loads from its bytes and, the same, from a recording; its game starts |
| Cross Chase (Fabrizio Caruso, 2018 and 2020) | Load and show their title, but the picture rolls: they set lines of 8 rows and leave the field's length, which makes 208 lines (76 Hz), too few for a monitor |
| Cross Chase (2021) | Doesn't run: its loader jumps to the program's start, where the file has no instructions |

Of the machine's own time, MAME's list `multi8_cass` has three tapes, which were not found: the demonstration tape
that came with it (`m8demo`), *Cannon Ball* and *Super Golf*.

BASIC's first screen and the colours agree with photographs of a real machine's.

Tests: `[multi8]` (`src/cores/multi8/tests/`), those marked "(local)" with the firmware.

## 9. Not done

- **Disks.** The ROM of the disk interface isn't dumped.
- **The RS-232C** plug and the option ROM cartridge.
- **The keyboard's own behaviour** beyond what the ROM asks of it.
- **A model card.** Commons has no photograph of the machine.

## 10. References

- MAME `src/mame/mitsubishi/multi8.cpp` (BSD-3-Clause, Angelo Salese): the maps and the ports. No code was taken.
- Takeda Toshiya's emulator of the machine: the keyboard's codes and the memory's planes, as facts. No code was taken.
- Hachibitto, *三菱MULTI8*: photographs of the keyboard and of BASIC, *Ice Block* and the demonstration tape running.
