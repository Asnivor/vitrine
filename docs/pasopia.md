# Toshiba Pasopia and Pasopia 7

Core id `pasopia`: Toshiba's home computers of 1982 (PA7010) and 1983 (PA7007).

## 1. Status

Built (2026-12-23):
- **Models.** The Pasopia 7 and the first Pasopia.
- **Picture.** 720 x 448 with the border, two rows to a line, 59.92 Hz, drawn as the beam goes.
- **Sound.** The beeper, and the 7's two SN76489s.
- **Tape.** WAV and CSW, recording, with the ROM's waits cut short.
- **PACs.** RAM of 16, 32 and 64K, blank or from an image, and the kanji ROM.
- **Disks.** Two drives, reading and writing.
- **Services.** Memory domains, registers, disassembler, tracer and hooks, on-screen keyboard, media slots, drive lights.

## 2. The machines

| `model` | Year | Picture | Sound | ROM |
|---|---|---|---|---|
| `pasopia7` (default) | 1983 | Three planes of 16K, 640 x 200 in 8 colours, a palette | Two SN76489s, beeper | BIOS 16K, T-BASIC7 32K |
| `pasopia` | 1982 | 16K of nine-bit words, 640 x 200 in 2 colours, 160 x 100 in 8 | Beeper | T-BASIC 32K |

Both have a Z80A at 3.99 MHz, 64K of RAM, a 6845, a CTC and a PIO. The version of the 7 with a liquid crystal display is
left out: MAME marks the only dump of its character ROM as bad.

## 3. The hardware as emulated

The Pasopia 7 is from its circuit diagrams and ROMs, the first Pasopia from MAME's driver and its ROM.

- **Raster.** 912 periods of 14.318 MHz a line and 262 lines, as the ROMs program the 6845: 59.92 Hz.
- **Memory.** Port &3C puts the ROMs, the 7's BIOS and its picture (&8000 to &BFFF) in place of RAM; writes go to the RAM
  under a ROM. With its bit 3 set, the next `IN` or `OUT` goes to memory.
- **The picture's memory on the 7.** One write reaches any of the three planes; a plane that is chosen but not connected
  gets &FF. Each byte of the green plane has an attribute: in the graphics mode 0 to 7 make it a character in that colour,
  8 dots of the green plane, and 9 to 15 dots in the colour of the lowest three bits. The CPU waits for the next character, which is an estimate.
- **Interrupts.** The CTC first in the chain, then the PIO, in mode 2.
- **Keyboard.** The PIO's port A chooses a column in each of three groups, port B reads it.
- **Beeper.** The CTC's channel 1 toggles a flip-flop, held clear while the PIO's bit A7 is low.
- **SN76489s.** At &3A and &3B, 1.997 MHz each; they hold the CPU for 64 clocks a byte (an estimate from the chip's data).
- **PACs.** Three ports hold an address and read or write a byte. RAM of 16, 32 or 64K, or the kanji ROM.
- **Disk unit.** A uPD765 at &E0 to &E6 with two drives.
- **Reset.** On the 7 the switch is a non-maskable interrupt: BASIC starts again and keeps the program. With STOP held it
  starts from cold.

## 4. Firmware

Local only; ids, sizes and SHA-1s are in [firmware.md](firmware.md). The 7's three ROMs are required.

## 5. Controls

"Key ..." buttons carry the legends. The 7's rows are from a small photograph; the places of CAPS, GRAPH, KANA, LABEL, 漢字
and the keypad's fourth column are guesses, and so is the whole arrangement of the first Pasopia.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `pasopia7` | |
| `pac1`, `pac2` | sync | `none` | A blank RAM PAC or the kanji ROM; `pac2` is the first Pasopia's |
| `disk_unit` | sync | off | With it BASIC asks at the start how many drives there are |
| `accelerate` | sync | on | Cuts the ROM's waits for the tape short |
| `volume`, `psg_volume` | cosmetic | 50, 75 | |

## 7. Media

| Slot | Files | |
|---|---|---|
| Tape | `.wav`, `.csw` | `CLOAD` or `CLOAD"NAME"`, Play, then `RUN` |
| PAC socket 1, 2 | `.bin`, `.pac` | The contents of a RAM PAC. `FILES` lists it, `RUN "NAME"` starts a program |
| Disk 1, 2 | `.dsk`, `.d88` and others, with `disk_unit` on | In before switching on: it starts by itself |

BASIC first asks for a number of files, and the 7 for a number of disk drives before that: Enter answers both. Names must
have the case they were saved with, mostly capitals: press CAPS first.

## 8. Checked with

On the Pasopia 7:

| Program | From | Result |
|---|---|---|
| Cross Chase, 2021 | disk | Starts by itself; plays |
| Ascend, Ruptus (both tapes of each joined) | tape, `CLOAD`, `RUN` | The loader and the game load; the first level |
| Pasopia Derby | tape | Its whole BASIC program loads and lists |
| Sample Program: NEON, DRAW3 | PAC | Draw |
| Pasopia Derby | PAC | Its title |
| The Golf, Blackjack | PAC | Stop with an error in their lines 30 and 190: written for the first Pasopia |

On the first Pasopia:

| Program | From | Result |
|---|---|---|
| The Golf | PAC and tape | Its title, with its four golfers in colour, and its first question. The tape takes some two and a half minutes |
| Blackjack | PAC | Its rules in colour; asks how strong the computer is to be |
| Sample Program: DOREMI | tape | Draws its staff and plays |
| Sample Program: NEON | PAC | Draws |

**Tapes.** With `accelerate` on, The Golf's program reached &9000 after 1,570 frames on the first model and 4,295 without
it; Pasopia Derby's on the 7 after 1,215 and 4,010.

**Speed.** Both run at some 230 frames a second in a release build, 3.8 times real time.

## 9. Not done

- The version with the liquid crystal display, the printer, the PA7234 PAC expander and the 4K PAC.
- Joysticks, which T-BASIC7 reads from a PAC of their own (its ROM knows the name `STICK`).
- A photograph for the model cards: none is freely licensed.

## 10. References

- MAME `src/mame/toshiba/pasopia.cpp`, `pasopia7.cpp`, `src/devices/bus/pasopia/` (BSD-3-Clause). No code was taken.
- The Pasopia 7's circuit diagrams, from its service documentation.
