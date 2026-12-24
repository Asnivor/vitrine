# Canon X-07

The handheld computer of 1983. What the core does, how it was checked and what is open is in [`docs/x07.md`](../../../docs/x07.md).

| File | Contents |
|---|---|
| `x07.h/.cpp` | The machine: memory, the gate array's ports, the NSC800's interrupts, the buzzer, the printer, settings and the factory |
| `t6834.h/.cpp` | The second processor: the display, the keyboard, the clock and the power |
| `serial_unit.h/.cpp` | The gate array's serial part, with the cassette's tones |
| `keyboard.h/.cpp` | The keys, with their contacts and characters |
| `tests/` | `[x07]`; those marked `[local]` need the firmware |

The registers, commands and characters are MAME's (`x07.cpp`, BSD-3-Clause, Sandro Ronco). The tape files are
`src/devices/storage/tape/formats/x07_tape/`'s.
