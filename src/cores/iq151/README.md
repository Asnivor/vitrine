# IQ 151

The school computer ZPA Nový Bor made in Czechoslovakia from 1984. What it does, how it was
checked and what is open is in [`docs/iq151.md`](../../../docs/iq151.md).

| File | Contents |
|---|---|
| `iq151.h/.cpp` | The machine: memory, ports, sound, media, settings and the factory |
| `keyboard.h/.cpp` | The key matrix, its rows and legends |
| `video.h/.cpp` | The VIDEO 32, VIDEO 64 and GRAFIK modules |
| `timing.h` | The raster and the clock |
| `tests/` | `[iq151]`; most need the firmware |

Written from ZPA's schematics and papers. What they leave open follows MAME's driver (BSD-3-Clause) and jIQ151 (GPL-3.0),
as behaviour: no code was taken.
