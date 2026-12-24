# Heathkit

Heath's All-in-One computers of 1979, the H88 and the H89. What they do, how it was checked and what is open is in
[`docs/heathkit.md`](../../../docs/heathkit.md).

| File | Contents |
|---|---|
| `heathkit.h/.cpp` | The models, settings, firmware and the factory |
| `h89.h/.cpp` | The computer's board: Z80, memory, ports, interrupts, single-step logic |
| `console.h/.cpp` | The H19 terminal with its keyboard, picture and beeper |
| `keyboard.h/.cpp` | The H19's keyboard in its real rows |
| `cassette_card.h/.cpp` | The H-88-5 cassette interface and its two recorders |
| `h17_drives.h/.cpp` | The H-17 disk controller's three drives as media slots |
| `tests/` | `[heathkit]`; they need the firmware, and some of them disks and a tape |

The hardware follows MAME's Heath and Zenith drivers (BSD-3-Clause) and what the ROMs do. No code was taken from them.
