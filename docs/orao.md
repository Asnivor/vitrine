# PEL Orao

Core id `orao`: the computer that PEL of Varaždin made from 1984 for the schools of Croatia. *Orao* is an eagle.

## 1. Status

Built 2026-12-24. Both models start, calculate, load memory and BASIC from tapes and read back what they write; a game from a TOSEC
tape plays.
- **Processor.** A 6502 at 1 MHz.
- **Picture.** 256x256 dots in black and white.
- **Sound.** The speaker, turned over by the program.
- **Keyboard.** The machine's 61 keys in their rows.
- **Cassette.** `.tap` files as the machine's own signal, WAV, CSW, and recording.
- **Services.** Memory domains, registers, disassembler, tracer and hooks, on-screen keyboard, tape panel.

## 2. The machines

| `model` | Year | |
|---|---|---|
| `102` | 1984 | Orao 102. BASIC asks its questions in Croatian |
| `103` | 1985 | Orao 103, sold as the YU 102. Its BASIC calls itself Eagle and speaks English; its monitor has the commands LMEM, LNK, EXIT and CIR |

## 3. The hardware as emulated

- **Memory.** 24K of RAM for programs (8K as first sold), 8K of picture at 6000h, 16K of ROM.
- **Picture.** 32 bytes a line, the lowest bit on the left. There is no interrupt, and no way to see where the beam is, so programs don't
  depend on the picture's timing. A line is taken to be 64 cycles and a frame 312 lines (50.08 Hz); it isn't documented.
- **Keyboard.** Twenty lines at addresses from 8000h on, one address line low for each pair, four or two keys in the upper bits.
- **Tape.** Read at 87FFh, where no key is.
- **Speaker and tape output.** Any access from 8800h to 8FFFh turns the output over, reads as well: the ROM's SOUND reads.

## 4. Firmware

Local only; the SHA-1s are in [firmware.md](firmware.md).

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `103` | |
| `ram` | sync | `24` | for programs, in K |
| `expansion` | sync | off | 8K of RAM at A000h |
| `accelerate` | sync | on | the ROM's waits are cut short while a tape plays |
| `colour` | cosmetic | `white` | the monitor's phosphor |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |

## 6. Media

| Slot | Files |
|---|---|
| Tape | `.tap` (with a list of its files, or as heard from a tape), `.wav`, `.csw` |

The machine starts in its monitor (`*`). `BC` and Enter starts BASIC; its two questions, the memory's size and the line's length, are
answered with Enter.

- **BASIC programs**: `LOAD""`, Enter and Play; then `RUN`.
- **Memory** (most games): `LMEM""`, Enter and Play, on the 103. It goes where it came from.

## 7. Checked with

A test ROM of our own (`tests/roms/orao`).

## 8. Open items

In the issue tracker, under [`core: orao`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+orao%22).

## 9. References

- The user's manual of the Orao.
- MAME `src/mame/sfrj/orao.cpp` and `src/lib/formats/orao_cas.cpp` (BSD-3-Clause, Miodrag Milanovic, Olivier Galibert): facts.
- Rama's photographs, Wikimedia Commons.
