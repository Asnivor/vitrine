# Heathkit

Heath's H8 of 1977 and its All-in-One computers of 1979, the H88 and the H89. What they do, how it was checked and what is open is in
[`docs/heathkit.md`](../../../docs/heathkit.md).

| File | Contents |
|---|---|
| `heathkit.h/.cpp` | The models, settings, firmware and the factory |
| `h89.h/.cpp` | The computer's board: Z80, memory, ports, interrupts, single-step logic |
| `h8.h/.cpp` | The H8: 8080, memory, ports, interrupts |
| `h8_panel.h/.cpp` | Its front panel: digits, keys, clock, stepping |
| `serial_console.h/.cpp` | The 8250 between a computer and the terminal |
| `cassette_card.h/.cpp` | The H-88-5 cassette interface and its two recorders |
| `h17_drives.h/.cpp` | The H-17 disk controller's three drives as media slots |
| `tests/` | `[heathkit]`; they need the firmware, and some of them disks and a tape |

The terminal, its keyboard and its picture are `H19Console` in `src/cores/shared/`.

The hardware follows MAME's Heath and Zenith drivers (BSD-3-Clause) and what the ROMs do. No code was taken from them.

Our own test ROMs (no firmware needed) are in `tests/roms/heathkit`: one for the terminal and one for each monitor.
