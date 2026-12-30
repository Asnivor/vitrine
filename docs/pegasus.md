# Aamber Pegasus

Core id `pegasus`: the Aamber Pegasus of Technosys Research Labs, Auckland (1981), a small 6809 computer whose programs
come in ROMs.

## 1. Status

Built (2026-12-23):
- **Picture.** Drawn by the CPU as on the machine: the monitor's own code fetches each line's characters. 32 x 16
  characters of 8 x 16 dots, programmable, black and white.
- **Eight monitor ROMs**, and five sockets for programs.
- **Keyboard**, with an on-screen one in the machine's rows.
- **Tape.** WAV and CSW, recording and loading.
- **Services.** Memory domains, registers, 6809 disassembler, tracer and hooks, tape panel.

The machine has no sound; the cassette output can be heard (`tape_volume`).

## 2. The hardware as emulated

- **Clock.** The 6809 at 1 MHz, 50 fields a second.
- **Memory.** Sockets 1 to 3 at &0000 to &2FFF, 24K of expansion RAM at &5000, 4K of RAM at &B000 whose last 512 bytes are
  the picture, sockets 4 and 5 at &C000, the monitor at &F000.
- **Picture.** A field interrupt starts a routine that, for each of 256 lines, sets the characters' line and jumps into
  &F600 to &F7FF. The ROM there holds instructions of no effect, 32 cycles for every 32 bytes, and their addresses fetch
  the line's characters. A program has about a fifth of the CPU's time. While the tape moves the picture is off.
- **ROMs' lines.** The board crosses the address and data lines of its sockets. Dumps in both orders are taken, told apart
  by their first bytes.
- **Where nothing answers** a read gives the accumulator, but never &20, for the monitor looks for programs by it.

## 3. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `monitor` | sync | `1.1-2674` | The monitor and the part number of its ROM |
| `ram` | sync | 28 | 4K, or 28K with the expansion |
| `tape_volume` | cosmetic | 0 | |

## 5. Media

| Slot | Files |
|---|---|
| ROM 1 to ROM 5 | `.bin`, `.rom`: 4K each, or a program of several ROMs as one file |
| Tape | `.wav`, `.csw` |

Put a program's ROMs in the sockets in their order: the machine starts again and its menu lists them. Press the first
letter of a name. BASIC 1.1: `SAVE` and `LOAD`, which ask for a file name.

## 6. Checked with

| Program | Result |
|---|---|
| Every monitor | Draws its menu |
| BASIC 1.1, XBASIC 1.0, Forth 1.3 | Calculate; a BASIC program saved to tape and loaded back |
| Forth 1.1 | Works with 4K of RAM; with 28K it says "DICTIONARY FULL" at the first number |
| Invaders 1.2 | Plays its screen after G |
| Tank 1.2 | Its loader (L) puts it in RAM, then T starts it |
| Galaxy Wars, Pascal 1.0, Word 1.2 | Start and take input |

Tests: `[pegasus]` (`src/cores/pegasus/tests/`): the monitors, ROMs from the menu, a program in three ROMs, a round trip on
tape, states and replay.

## 7. Open items

In the issue tracker, under [`core: pegasus`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+pegasus%22).

## 8. References

- MAME `src/mame/tab.nz/pegasus.cpp` (BSD-3-Clause, Robbbert): the connections, the crossed lines, the first bytes of the
  later ROMs. MAME draws the picture by other means.
- The monitors themselves: how the picture is made.
