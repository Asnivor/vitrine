# MOS Technology KIM-1

Core id `kim1`: the board that MOS Technology sold from 1976 to show its 6502, later Commodore's.

## 1. Status

- **The machine.** The 6502 at 1 MHz, two 6530s with the monitor in them, six digits, 23 keys and the SST switch.
- **Programs.** Files straight into memory; cassettes through the monitor's own routines.
- **Sound.** A loudspeaker on the application connector's PA0, where The First Book of KIM has one.

The picture is the board, drawn by `src/cores/boards`: its digits are as bright as the time the program lights them for, and
its keys can be clicked. The memory domain `Display` holds what each place shows, from the left.

## 2. The hardware as emulated

- **Memory.** 1K at 0000 and 64 bytes in each 6530 (1780 to 17FF). Only 8K is decoded, so that the vectors at FFFA are the
  monitor's. `ram` can fill the board's sockets (0400 to 13FF) and the space above 2000.
- **Keys and digits** share the first 6530's ports: a 74145 chooses a row of keys or a digit.
- **Single steps.** SST on: an NMI after each instruction outside the monitor. The program sets the NMI vector, 17FA, to 1C00
  first, as on the real one.
- **Cassette.** The PLL that tells 3700 from 2400 Hz is a counter of half waves. Tapes are read as sound; `.kim` files are made
  into sound first.

## 3. Controls

Host keys: 0 to 9 and A to F; AD Left, DA Right, + Up or Space, GO Enter, PC P, ST S, RS R, SST T.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `ram` | sync | 5K | 1K, 5K, 53K |
| `volume` | cosmetic | 50 |  |

## 5. Media

| Slot | Files | How it starts |
|---|---|---|
| Program | `.hex` `.ptp` `.txt` `.bin` `.prg` | Its start is on the display: GO |
| Tape | `.kim` `.wav` `.csw` | From the monitor, below |

Raw bytes go to 0200. To load a tape: `AD 00F1 DA 00` (decimal mode off), `AD 17F9 DA` and the program's number (00 is any),
`AD 1873 GO`, then Play. The display says 0000 when it is in, FFFF when it was wrong.

## 6. Firmware

All local only: no permission to redistribute them has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 7. Checked with

Tests `[kim1]`: keying in, running, single steps, files, a tape through the monitor, Microchess from its cassette (local), states
and replay. Our own test ROM: `tests/roms/kim1`.

## 8. Open items

In the issue tracker, under [`core: kim1`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+kim1%22).

## 9. References

- MOS Technology's KIM-1 User Manual and its schematic; The First Book of KIM.
