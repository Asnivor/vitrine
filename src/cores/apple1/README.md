# Apple 1

Steve Wozniak's board of 1976. What it does, how it was checked and what is open is in
[`docs/apple1.md`](../../../docs/apple1.md).

| File | Contents |
|---|---|
| `apple1.h/.cpp` | The machine: clock and refresh, memory, PIA, media, settings and the factory |
| `terminal.h/.cpp` | The terminal half of the board: 40 x 24 characters, a cursor, and nothing else |
| `keyboard.h/.cpp` | An ASCII keyboard on the board's socket |
| `cassette_interface.h/.cpp` | Apple's cassette card, and the accelerated loading |
| `devices/storage/program/apple1` | `.snp` files and monitor text |
| `tests/` | `[apple1]`; most need the firmware and the tapes |

Written from the Apple 1 Operation Manual and the cassette interface's manual, with MAME's driver (BSD-3-Clause) as a
reference for the PIA's wiring and the font's order.
