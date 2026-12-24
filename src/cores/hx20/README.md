# Epson HX-20

The HX-20 and its European version. What the core does, how it was checked and what is open is in
[`docs/hx20.md`](../../../docs/hx20.md).

| File | Contents |
|---|---|
| `hx20.h/.cpp` | The machine: both processors, memory, ports, power, settings and the factory |
| `keyboard.h/.cpp` | The keys, each country's legends, the DIP switches and the printer's switch |
| `microcassette.h/.cpp` | The microcassette drive: its command register, reels, head and tape |
| `rom_cartridge.h/.cpp` | The ROM cartridge that goes in the drive's place |
| `serial_computer.h/.cpp` | A computer on the RS-232 port that sends a listing, bit by bit |
| `tests/` | `[hx20]`; those marked `[local]` need the firmware |

The ports' wiring, the keyboard, the drive and the cartridge are from MAME (BSD-3-Clause,
`licenses/MAME-hx20-BSD-3-Clause.txt`); the rest is our own code. The devices are
[`cpu/m6801`](../../devices/cpu/m6801/README.md) (as the HD6301), [`video/upd7227`](../../devices/video/upd7227/README.md),
[`printer/epson_m160`](../../devices/printer/epson_m160/README.md) and
[`rtc/mc146818`](../../devices/rtc/mc146818/README.md).
