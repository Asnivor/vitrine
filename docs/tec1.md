# TEC-1

Core id `tec1`: the Z80 kit that Talking Electronics magazine of Melbourne sold from 1983, and the TEC-1A with JMON.

## 1. Status

- **The machine.** The Z80, a 2K monitor, 2K of RAM, six digits, twenty keys, a loudspeaker with a light across it.
- **Monitors.** MON-1, 1A, 1B and 2 for the TEC-1; JMON and its utilities for the TEC-1A, with the tape.
- **Programs.** Files straight into memory; what is in the monitors: Nim, Invaders, Luna Lander and tunes.

The picture is the board, drawn by `src/cores/boards`: its digits are as bright as the time the program lights them for, and
its keys can be clicked. The memory domain `Display` holds what each place shows, from the left.

## 2. The hardware as emulated

- **Clock.** A 4049 with a trimmer on the TEC-1, 250 kHz to 2 MHz (`speed`), which the tunes follow; 1.79 MHz on the TEC-1A.
- **Keys.** The 74C923 encoder keeps the last key's code, and its "data available" line is the NMI.
- **Digits.** Each has a bit of port 1 and lights port 2's segments. Port 1's bit 7 is the loudspeaker.

## 3. Controls

Host keys: 0 to 9 and A to F; AD Left, + Up or Space, - Down, GO Enter, RESET R, and Shift.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `monitor` | sync | 1B | 1, 1A, 1B, 2 (TEC-1) |
| `speed` | sync | 1 MHz | 250 kHz, 500 kHz, 2 MHz (TEC-1) |
| `ram` | sync | 2K | 4K, 14K (TEC-1) |
| `volume` | cosmetic | 50 |  |

## 5. Media

| Slot | Files | How it starts |
|---|---|---|
| Program | `.hex` `.txt` `.bin` | GO |
| Tape | `.wav` `.csw`, TEC-1A only | From JMON's menu |

Raw bytes go to 0800 with MON-1, to 0900 with the others. MON-1's own programs: `AD 0008 GO GO` Invaders, `0010` Nim, `0018` Luna Lander, `0028`
and `0030` tunes.

## 6. Firmware

All local only: no permission to redistribute them has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 7. Checked with

Tests `[tec1]`: every monitor: keying in and running, files, states and replay. Our own test ROM: `tests/roms/tec1`.

## 8. Open items

In the issue tracker, under [`core: tec1`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+tec1%22).

## 9. References

- Talking Electronics, issues 10 to 15. MAME `src/mame/homebrew/tec1.cpp` (BSD-3-Clause, Robbbert): the wiring of the ports and keys
  follows it, with its notice.
