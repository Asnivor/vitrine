<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Socrates

| File | What |
|---|---|
| `socrates.cpp` | the console: banks, ports, the picture, the two voices, the models |
| `keyboard.h/.cpp` | the keyboard, its pads, the mouse, and the chip that receives them |
| `colours.h` | the gate array's 256 colours |

The map, the picture, the voices, the keyboard's codes and the levels behind the colours come from MAME (BSD-3-Clause), see `THIRD-PARTY-NOTICES.md`.
What it does, how it was checked and what is open is in [`docs/socrates.md`](../../../docs/socrates.md). `tests/` has `[socrates]`, with the real
ROMs and cartridges, which are local.
