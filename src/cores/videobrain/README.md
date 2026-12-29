# VideoBrain

The VideoBrain Family Computer of 1977, with an F8 processor and cartridges. What it does, how it was checked and what is open is in
[`docs/videobrain.md`](../../../docs/videobrain.md).

| File | Contents |
|---|---|
| `videobrain.h/.cpp` | The machine: the two clocks, the shared bus, ports, sound, the joysticks' timer, settings and the factory |
| `controls.h/.cpp` | The keyboard and four joysticks |
| `cartridge.h/.cpp` | Plain cartridges and four boards with more ROM or RAM |
| `expander1.h/.cpp` | The Expander 1: its MK3870, two recorders and the lines to the console |
| `tests/` | `[videobrain]`; most need the firmware |

Its chips are devices: `src/devices/cpu/f8/`, `src/devices/io/f3853/` and `src/devices/video/uv201/`. The wiring follows
MAME's VideoBrain driver (BSD-3-Clause, Curt Coder, hap; see `THIRD-PARTY-NOTICES.md`).
