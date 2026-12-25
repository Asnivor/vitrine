# Compucolor II

Intelligent Systems' computer of 1977, in the case of a colour television. What it does, how it was checked and what is open is in
[`docs/compucolor.md`](../../../docs/compucolor.md).

| File | Contents |
|---|---|
| `compucolor.h/.cpp` | The machine: memory, ports, the picture, settings and the factory |
| `keyboard.h/.cpp` | The deluxe keyboard |
| `disks.h/.cpp` | The drives, whose bits go straight to the TMS5501's serial port |
| `tests/` | `[compucolor]`; most need the firmware |

The wiring follows MAME's Compucolor II driver (BSD-3-Clause, Curt Coder; see `THIRD-PARTY-NOTICES.md`).
