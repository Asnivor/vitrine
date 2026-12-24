# Bandai RX-78

Bandai's home computer of 1983, for games on cartridge. What it does, how it was checked and what is open is in
[`docs/rx78.md`](../../../docs/rx78.md).

| File | Contents |
|---|---|
| `rx78.h/.cpp` | The machine: memory, ports, interrupts, cartridges, tape, printer, settings and the factory |
| `video.h/.cpp` | The six planes, their colours and layers |
| `keyboard.h/.cpp` | The matrix, its rows and the two joysticks |
| `tests/` | `[rx78]`; those marked "(local)" need the firmware |

The ports and planes follow MAME's RX-78 driver (BSD-3-Clause); the interrupts were worked out from the software. No code was taken.
