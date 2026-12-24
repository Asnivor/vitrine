# Juku

Estonia's school computer, the E5101 and the E5104. What it does, how it was
checked and what is open is in [`docs/juku.md`](../../../docs/juku.md).

| File | Contents |
|---|---|
| `juku.h/.cpp` | The machine: memory, ports, sound, media, settings and the factory |
| `keyboard.h/.cpp` | The key matrix, its rows and legends |
| `video.h/.cpp` | The picture out of two timers |
| `mouse.h/.cpp` | The mouse on the first port |
| `tests/` | `[juku]`; most need the firmware |

The wiring follows MAME's Juku driver (BSD-3-Clause). No code was taken.
