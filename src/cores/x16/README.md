<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Commander X16

Status, loading and what is open: [`docs/x16.md`](../../../docs/x16.md).

| File | What it is |
|---|---|
| `x16.cpp` | the machine: memory map, the 6522s and what is on them, interrupts, settings |
| `smc.cpp`, `i2c_bus.cpp` | the management controller and the bus it shares with the clock chip |
| `keyboard.cpp` | the keys, their numbers and their repeating |
| `media.cpp` | the card's slot and the cartridge's |
| `programs.cpp` | cards made for single programs and listings |

VERA is in `devices/video/vera`, the SD card in `devices/storage/sd_card`, the clock in `devices/rtc/mcp7940n` and the
cartridge file in `devices/storage/cartridge/x16_crt`.

`smc.cpp` and parts of `x16.cpp` are derived from the Commander X16 emulator, 2-clause BSD; each file says so.
