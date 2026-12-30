# Tesla PMI-80

Core id `pmi80`: the trainer in a yellow box with which Czechoslovak schools taught the 8080 from 1982.

## 1. Status

- **The machine.** The 8080 at 1.11 MHz, 1K of ROM, 1K of RAM, nine digits, 25 keys, two 8255s.
- **Programs.** Files straight into memory or into the second ROM socket; cassettes through the monitor.

The picture is the board, drawn by `src/cores/boards`: its digits are as bright as the time the program lights them for, and
its keys can be clicked. The memory domain `Display` holds what each place shows, from the left.

## 2. The hardware as emulated

- **Digits and keys** share the 8255 at F8: port A has the segments, port C chooses the digit and reads three keys.
- **I** is an interrupt with RST 7 on the bus.
- **Cassette.** Bursts of a tone, which a detector turns into a level; the detector lets go a millisecond after the tone does.
- The second 8255, at F4, is the user's: nothing hangs on it.

## 3. Controls

Host keys: 0 to 9 and A to F; = Enter, EX G, M M, L L, S S, R R, BR Q, I I, RE Backspace.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| none | | | |

## 5. Media

| Slot | Files | How it starts |
|---|---|---|
| Program | `.hex` `.txt` `.bin` | EX twice, then = |
| Tape | `.wav` `.csw` | L and a number, then Play |

Raw bytes go to 1C00, and a file of a whole kilobyte to the ROM socket at 0400, where it stays until the power goes off. The board has no loudspeaker, and makes no sound.

## 6. Firmware

All local only: no permission to redistribute them has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 7. Checked with

Tests `[pmi80]`: keying in, running, files, states and replay. Programs of the PMI-80's users, from the web emulator at
p3t3.org/pmi80: *Cosmos* and *Pong*, *Whole*, *Tetris 1D*, *Maze*, two demos and a stopwatch as ROMs, and one in memory. Our own test ROM: `tests/roms/pmi80`.

## 8. Open items

In the issue tracker, under [`core: pmi80`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+pmi80%22).

## 9. References

- Tesla's PMI-80 handbook. MAME `src/mame/tesla/pmi80.cpp` (BSD-3-Clause, Robbbert): the ports and keys follow it, with its notice.
