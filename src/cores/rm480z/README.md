# Research Machines LINK 480Z

The 380Z's successor of 1981, both marks. What it does, how it was checked and what is open is in
[`docs/rm480z.md`](../../../docs/rm480z.md).

| File | Contents |
|---|---|
| `rm480z.h/.cpp` | The machine: the ROMs' pages, ports, timers, cassette, settings and the factory |
| `video.h/.cpp` | The text and the graphics |
| `keyboard.h/.cpp` | The matrix, the rows and the counter that looks at the keys |
| `tests/` | `[rm480z]`; most need the firmware |

The wiring follows the service manual and MAME's driver (BSD-3-Clause, Robin Sergeant). No code was taken from it.
