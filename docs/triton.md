# Transam Triton

Core id `triton`: the Transam Triton, an 8080 kit published in *Electronics Today International* in November 1978 and sold
by Transam Components, London.

## 1. Status

Built (2026-12-23):
- **Four levels** of its ROMs, as Transam sold them.
- **Picture.** The SF.F96364's 64 x 16 characters with its scrolling, block graphics or small letters.
- **Keyboard** through its KR2376 encoder, with an on-screen one, and the panel's buttons.
- **Tape** at 300 baud: WAV and CSW, recording and loading. **Printer** on the serial output.
- **Services.** Memory domains, registers, 8080 disassembler, tracer and hooks, tape panel.

## 2. The machines

| `model` | CPU | Holds |
|---|---|---|
| `l4.1` | 0.8 MHz | A 1K monitor and 2K BASIC |
| `l5.1` | 0.8 MHz | The Humbug monitor and BASIC L5.1 |
| `l5.2` | 2 MHz | Humbug 5.2, BASIC, the TRAP assembler |
| `l7.2` | 2 MHz | Monitor 7.2, 8K BASIC, TRAP |

## 3. The hardware as emulated

- **Memory.** 4K of EPROM, the picture's 1K at &1000, 3K of RAM at &1400, up to five 8K cards from &2000 (`ram_cards`),
  EPROM cards at &C000 and &E000.
- **Picture.** 1.008 MHz, 312 lines. A character goes to the controller through a latch with a strobe, and a PROM makes
  the controller's command of it.
- **Tape.** 2400 Hz for a one and 1200 Hz for a zero, through an AY-5-1013: eight data bits and two stop bits. Port 7's top
  bit is the motor's relay.
- **Panel.** Reset, clear screen and initialise, each its own interrupt, and pause, which stops the CPU. An 800 Hz buzzer.

## 4. Firmware

All local only. The ids, sizes and SHA-1s are in [firmware.md](firmware.md).

## 5. Using it

The first monitor tests all the memory, slowly: with five cards `TRITON READY` comes after about eight seconds. The
monitors list their functions as letters.

| Level | BASIC | To tape | From tape |
|---|---|---|---|
| 4.1 | `T` | `O`, a name, Enter | `I`, the name, Enter, Play |
| 5.1, 5.2 | `Y` to INITIALISE?, then `T` | `O` | `I` |
| 7.2 | `J`, Enter for all the memory | `O` | `I` |

Ctrl+C goes back to the monitor. `T` in level 7.2 is TRAP.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `l7.2` | |
| `ram_cards` | sync | 5 | |
| `volume` | cosmetic | 60 | |
| `characters` | cosmetic | graphics | Or the PROM with small letters |

## 7. Media

| Slot | Files |
|---|---|
| EPROMs | `.bin`, `.rom` |
| Tape | `.wav`, `.csw` |

No recordings of its software were found, only ROMs.

## 8. Checked with

All four levels start and take input; BASIC L4.1 and L5.1 and the 8K BASIC list and calculate; TRAP shows its menu. A
BASIC program goes to tape and comes back on level 4.1, and by the 8K BASIC's `SAVE ("NAME")` and `LOAD ("NAME")` on level 7.2 (the name in
brackets; a program that has been loaded runs by itself).

Tests: `[triton]` (`src/cores/triton/tests/`).

## 9. Open items

In the issue tracker, under [`core: triton`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+triton%22).

## 10. References

- MAME `src/mame/transam/triton.cpp` (BSD-3-Clause, Nigel Barnes): the connections. Its cassette isn't connected.
