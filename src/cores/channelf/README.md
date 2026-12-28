<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Fairchild Channel F

The first console with a processor, and those made from it. What it does, how it was checked and what is open is in
[`docs/channelf.md`](../../../docs/channelf.md).

| File | Contents |
|---|---|
| `channelf.h/.cpp` | The console: ports, buttons, models and the factory |
| `video.h/.cpp` | The picture's memory and counters, and when a dot is written |
| `tone.h` | The three tones and the first consoles' loudspeaker |
| `cartridge.h/.cpp` | The cartridge boards |
| `tests/` | `[channelf]` |

The processor is `src/devices/cpu/f8/`, and the cartridges' timer `src/devices/io/f3853/`.
