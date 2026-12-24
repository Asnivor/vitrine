# Robotron A 5105

East Germany's last school computer, the BIC, of 1989. What it does, how it was
checked and what is open is in [`docs/a5105.md`](../../../docs/a5105.md).

| File | Contents |
|---|---|
| `a5105.h/.cpp` | The machine: memory, ports, sound, media, settings and the factory |
| `keyboard.h/.cpp` | The key matrix, its rows and legends, and the joysticks |
| `video.h/.cpp` | The U82720 with the VIS: text, graphics, colours, cursor |
| `tests/` | `[a5105]`; most need the firmware |

Written from the ROM's commented listing. What it leaves open follows MAME's driver (BSD-3-Clause). No code was taken.
