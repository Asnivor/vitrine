# Micro-Professor MPF-I Plus

Core id `mpf1p`: Multitech's MPF-I Plus, or MPF-IP, of 1983. For its smaller brother see [mpf1.md](mpf1.md).

## 1. Status

- **The machine.** The Z80 at 1.79 MHz, 4K of RAM, two 8255s, twenty characters of 14 segments, 49 keys, a loudspeaker and two lamps.
- **The monitor.** 8K, with an editor, a line assembler and a two-pass assembler.
- **Socket U3.** BASIC (the default) or Forth.
- **Add-on boards.** The printer (PRT-MPF-IP), whose ROM has the disassembler, and the speech board (SSB-MPF-IP).
- **Programs.** Files straight into memory; cassettes through the monitor, both ways.

The picture is the machine, drawn after a photograph: its keys can be clicked. With the printer, its paper lies beside it. The memory
domain `Display` holds the characters shown, from the left; the monitor's cursor is a `[`.

## 2. The hardware as emulated

- **Characters and keys.** The first 8255's twenty lines each choose a character, low, and with it a column of three keys. The second's
  ports A and B are the segments, low, and port C has the rows.
- **Single steps.** While the second 8255's port C bit 4 is low, a counter pulls NMI at the fifth instruction fetch. A halted processor
  goes on fetching, so a HALT can be stepped over as well.
- **Printer.** The same mechanism as the MPF-I's, 20 characters of seven columns.
- **Speech.** A TMS5220 at 640 kHz. It holds the processor while its buffer is full.

## 3. Controls

The keys are where a PC has them. Left Ctrl is CONTROL, F10 is RESET, the arrows are the arrows and Backspace is the left one. The
keys' second signs are the machine's own: `*` is SHIFT and 0, `=` SHIFT and O, `+` SHIFT and P, `-` SHIFT and I.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `socket` | sync | basic | U3, at 2000: empty, BASIC or Forth |
| `printer`, `speech` | sync | off | the add-on boards |
| `volume` | cosmetic | 50 | not the speech's |

## 5. What to type

Wait until the greeting has moved in (about five seconds, ten with the printer).

| | |
|---|---|
| Control+B | BASIC or Forth, then Enter |
| Control+L, Control+A | the line assembler, the two-pass assembler |
| Control+E | the editor |
| Control+D | the disassembler, with the printer: `F000 F010` Enter |
| Control+P | the printer on and off |
| `MF000` Enter | memory; `MF000:3E 03` changes it; with the printer `M0.10` lists it |
| `SF000` Enter, then `S` | single steps |
| `GF000` Enter | run |
| `G5000` Enter | the speech board's clock, which speaks on the minute; `MF802:58` first puts it two seconds before one |

## 6. Media

| Slot | Files | How it starts |
|---|---|---|
| Program | `.hex` `.txt` `.bin` | `GF000`; raw bytes go to F000 |
| Tape | `.wav` `.csw` | `L`, the recording's name of four letters, Enter, then Play |

To record: `WF000 F0FF NAME`, Record, Enter.

## 7. Firmware

All local only: Flite Electronics, which owns the rights, let the electrickery.nl archive show them, not everyone. The ids, sizes
and SHA-1s are in [firmware.md](firmware.md).

## 8. Checked with

Tests `[mpf1p]`: memory, steps, files, a tape written and read back, BASIC, Forth, the assembler, a listing printed, speech, states
and replay. The printed memory dump is the one in the User's Manual. Our own test ROM: `tests/roms/mpf1p`.

## 9. Not done

- The TV boards (TVA-MPF-IP, TVB-MPF-IP), the I/O and memory board (IOM-MPF-IP), the EPROM programmer, and the sound board, whose ROM
  for this machine hasn't been dumped.
- The battery that keeps the memory.
- The speech has been measured, not listened to.
- A printer pulse of 4.4 ms is worked out from the program, which would miss one in each character at the manual's round 4 ms.

## 10. References

- The [User's Manual](https://electrickery.nl/comp/mpf1/doc/) and [photographs](https://electrickery.nl/comp/mpf1plus/) at
  electrickery.nl.
- MAME `src/mame/multitech/mpf1p.cpp` and `src/devices/bus/multitech/mpf1` (BSD-3-Clause, Wilbert Pol, Curt Coder, Nigel Barnes): the
  ports, the keys and the boards' addresses follow it, with its notice.
