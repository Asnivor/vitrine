# Mitsubishi MULTI 8

Mitsubishi's home computer of 1983. What it does, how it was checked and what is open is in
[`docs/multi8.md`](../../../docs/multi8.md).

| File | Contents |
|---|---|
| `multi8.h/.cpp` | The machine: memory, ports, interrupts, settings and the factory |
| `tape_line.h/.cpp` | The cassette's tones and the serial chip's bits |
| `video.h/.cpp` | The CRTC, the graphics planes and the text over them |
| `keyboard.h/.cpp` | The keyboard's processor as the ports show it, its codes and rows |
| `tests/` | `[multi8]`; those marked "(local)" need the firmware |

The maps follow MAME's Multi 8 driver (BSD-3-Clause), the keyboard's codes are facts from Takeda Toshiya's emulator, and the times are
from the machine's ROM. No code was taken. The tape files are `src/devices/storage/tape/formats/pc88_tape/`'s.
