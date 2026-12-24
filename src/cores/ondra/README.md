# Ondra SPO 186

The small school and home computer Tesla Liberec made in Czechoslovakia from 1985. What it does, how it was
checked and what is open is in [`docs/ondra.md`](../../../docs/ondra.md).

| File | Contents |
|---|---|
| `ondra.h/.cpp` | The machine: memory, ports, sound, media, settings and the factory |
| `keyboard.h/.cpp` | The key matrix, its rows and legends, and the joysticks |
| `tone.h/.cpp`, `tone_periods.cpp` | The multivibrator of seven tones, and one recorded period of each (from JOndra) |
| `tests/` | `[ondra]`; most need the firmware |

Written from the schematic. What it leaves open follows JOndra (GPL-3.0), whose recorded tones are here, and MAME's driver
(BSD-3-Clause).
