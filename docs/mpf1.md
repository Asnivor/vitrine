# Micro-Professor MPF-I

Core id `mpf1`: Multitech's Z80 trainer of 1981, from the company that became Acer.

## 1. Status

- **The machine.** The Z80 at 1.79 MHz, an 8255, a PIO and a CTC, six digits, 36 keys, a loudspeaker, the TONE and HALT lamps.
- **Models.** The MPF-I with its 2K monitor, and the MPF-IB, whose 4K ROM has a small BASIC in the upper half.
- **Add-on boards.** The printer (PRT-MPF), the speech board (SSB-MPF) and the sound board (SGB-MPF), together if you like.
- **Programs.** Files straight into memory; cassettes through the monitor, both ways.

The picture is the board, drawn by `src/cores/boards` after the User's Manual's drawing: its keys can be clicked. With the
printer, its paper lies beside it. The memory domain `Display` holds what each digit shows, from the left.

## 2. The hardware as emulated

- **Digits and keys.** Port C bits 0 to 5 choose a digit when high and a column of keys when low; port B has the segments, port A
  the rows.
- **Single steps.** While port C bit 6 is low, a counter pulls NMI at the fifth instruction fetch. The monitor's return from a step
  takes four. A halted processor goes on fetching, so a HALT can be stepped over as well. MONI pulls the same line.
- **Interrupts.** INTR, the CTC, then the PIO, both of which are there for the user.
- **Printer.** A head of seven elements swept over 144 columns by a motor that brings it back too. The program watches a pulse for
  every column (4.4 ms) and the switch at the left; a line takes 1.25 s.
- **Speech.** A TMS5200 at 640 kHz. It holds the processor while its buffer is full.
- **Sound.** An AY-3-8910 at the processor's clock.

## 3. Controls

Host keys: 0 to 9 and A to F; ADDR Left, DATA Right, + Up or Space, - Down, GO Enter, STEP S, PC P, REG R, TAPE WR W, TAPE RD T,
MONI M, INTR N, RS Backspace, the user's key Shift (the MPF-IB's BASIC uses it as its shift).

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `socket` | sync | empty | U7, at 2000: the BASIC sold for the MPF-I, or 2K more of memory |
| `printer`, `speech`, `sound_board` | sync | off | the add-on boards |
| `volume` | cosmetic | 50 | not the speech's |

## 5. What to key in

| | |
|---|---|
| BASIC | `ADDR 0800 GO` on the MPF-IB, `ADDR 2000 GO` with BASIC-MPF in the socket |
| Printer | `ADDR 6000 GO` disassembles: then first address `+` last address `+` offset `GO`. `6300` prints memory, `6400` lists a BASIC program, `6500` feeds a line |
| Speech | `ADDR 5000 GO` a talking clock, `ADDR 51DC GO` all its words |
| Sound | `ADDR C200 GO` a piano on the keys |

The add-on boards' programs beep at each key: press them slowly.

## 6. Media

| Slot | Files | How it starts |
|---|---|---|
| Program | `.hex` `.txt` `.bin` | `PC GO` |
| Tape | `.wav` `.csw` | `TAPE RD`, the recording's four-figure number, `GO`, then Play |

Raw bytes go to 1800. To record: `TAPE WR`, a number `+` first address `+` last address, Record, `GO`.

## 7. Firmware

All local only: Flite Electronics, which owns the rights, let the electrickery.nl archive show them, not everyone. The ids, sizes
and SHA-1s are in [firmware.md](firmware.md).

## 8. Checked with

Tests `[mpf1]`: both models' keys, steps, files and BASIC, a tape written and read back, a listing printed, speech and piano, states
and replay. Our own test ROM: `tests/roms/mpf1`.

## 9. Not done

- The EPROM programmer (EPB-MPF), Bardehle's video board, the extra vocabulary ROMs of the speech board (they would be where the
  printer's ROM is), and more memory than the board has sockets for, which the sound board's music player for the AY needs.
- The speech has been measured, not listened to. How long the head stays at home and takes to come back is worked out from
  "0.8 lines a second" and the chart in the printer's manual.

## 10. References

- The User's Manual, the PRT-MPF and SSB-MPF manuals and the annotated ROMs at [electrickery.nl](https://electrickery.nl/comp/mpf1/).
- MAME `src/mame/multitech/mpf1.cpp` and `src/devices/bus/multitech/mpf1` (BSD-3-Clause, Wilbert Pol, Curt Coder, Nigel Barnes): the ports, the
  keys and the boards' addresses follow it, with its notice.
