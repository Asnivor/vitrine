# Synertek SYM-1

Core id `sym1`: a KIM-1 grown up, sold from 1978, first as the VIM-1.

## 1. Status

- **The machine.** The 6502 at 1 MHz, SUPERMON 1.0 or 1.1, three 6522s and a 6532, six digits, 28 keys and a beeper.
- **Programs.** Files straight into memory; cassettes in the KIM-1's format and the SYM's faster one, through SUPERMON.

The picture is the board, drawn by `src/cores/boards`: its digits are as bright as the time the program lights them for, and
its keys can be clicked. Their places and signs are after a photograph of an original board (parhamdata.com/Sym1). The memory domain `Display` holds what each place shows, from the left.

## 2. The hardware as emulated

- **Memory.** Up to 4K on the board and 32K with an expansion; the third 6522 can write-protect each K after the first, and the
  monitor's own RAM at A600.
- **ROM.** SUPERMON at 8000. Its last bytes stand at FF80 until the monitor takes the power-on signal away, then the 6532's RAM.
- **DEBUG ON and OFF** switch the single steps, an NMI after each instruction outside the monitor.

## 3. Controls

Host keys: 0 to 9 and A to F; GO G, REG R, MEM M, CR Enter, - Up, the arrow key Right or Space, LD 2 L, SAV 2 V, RST T, DEBUG ON O and
OFF I, and Shift.

## 4. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `ram` | sync | 4K | 1K, 2K, 4K, 32K |
| `monitor` | sync | 1.1 | 1.0 |
| `sockets` | sync | empty | BASIC and RAE-1, for a terminal |
| `volume` | cosmetic | 50 |  |

## 5. Media

| Slot | Files | How it starts |
|---|---|---|
| Program | `.hex` `.ptp` `.txt` `.bin` `.prg` `.kim` | CR, then GO and CR |
| Tape | `.wav` `.csw` | LD 1 or LD 2, then Play |

Raw bytes go to 0200. After the power is on, the first key only tells the monitor that its owner is at the pad.

## 6. Firmware

All local only: no permission to redistribute them has been found. The ids, sizes and SHA-1s are in
[firmware.md](firmware.md).

## 7. Checked with

Tests `[sym1]`: both monitors: keying in, running, files, states and replay. Our own test ROM: `tests/roms/sym1`.

## 8. Open items

In the issue tracker, under [`core: sym1`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+sym1%22).

## 9. References

- Synertek's SYM-1 Reference Manual and schematic. MAME `src/mame/synertek/sym1.cpp` (GPL-2.0-or-later) was read; no code was taken.
