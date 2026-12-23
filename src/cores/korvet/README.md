# Korvet

The Soviet school computer of 1987, the teacher's PK8020 and the pupil's PK8010. What it does, how it was checked and what
is open is in [`docs/korvet.md`](../../../docs/korvet.md).

| File | Contents |
|---|---|
| `korvet.h/.cpp` | The machine: memory maps, picture, text, ports, interrupts, sound, media, settings and the factory |
| `keyboard.h/.cpp` | The keyboard's eleven lines, read as memory, in its real rows |
| `tests/` | `[korvet]`; they need the firmware |

The hardware follows MAME's PK8020 driver (BSD-3-Clause), Sergey Erokhin's Korvet emulator (GPL-2.0-or-later) and the
sync PLM in UncleJey/pk8020 (Apache-2.0), checked against what the ROMs do. No code was taken from them.
