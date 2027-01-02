<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Game Boy

`gameboy.cpp` is the console round the chip: the buttons, the tilt, the panel's colours and its slowness, the cartridge slot and its battery.
`debug.h` is the debugger's view of the processor. The chip and the cartridges' boards are in
[`devices/soc/game_boy`](../../devices/soc/game_boy/README.md), the printer on the link cable in
[`devices/printer/game_boy_printer`](../../devices/printer/game_boy_printer/README.md). What is modelled, how it was checked and what is open is in
[`docs/gameboy.md`](../../../docs/gameboy.md). `tests/` has `[gameboy]`, with test programs and cartridges, which are local.
