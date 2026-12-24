# TRS-80 Model 100

The Model 100, the Tandy 102 and the Tandy 200. What the core does, how it was checked and what is open is in
[`docs/m100.md`](../../../docs/m100.md).

| File | Contents |
|---|---|
| `m100.h/.cpp` | The machines: memory, ports, power, settings and the factory |
| `keyboard.h/.cpp` | The 72 keys, the same on all three |
| `serial_computer.h/.cpp` | A computer on the serial port that sends a listing, and what turns BASIC's tokens into one |
| `tests/` | `[m100]`; those marked `[local]` need the firmware |

The ports' wiring is from MAME's `kyocera.cpp` (BSD-3-Clause, `licenses/MAME-kyocera-BSD-3-Clause.txt`); the rest is our own
code, written from the ROMs. The devices are [`cpu/i8080`](../../devices/cpu/i8080/README.md) (its I8085),
[`io/i8155`](../../devices/io/i8155/README.md), [`io/im6402`](../../devices/io/im6402/README.md),
[`video/hd44102`](../../devices/video/hd44102/README.md) and [`video/hd61830`](../../devices/video/hd61830/README.md).
