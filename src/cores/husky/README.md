# Husky and Husky Hunters

Britain's rugged computers of the early 1980s. What the core does, how it was checked and what is open is in
[`docs/husky.md`](../../../docs/husky.md).

| File | Contents |
|---|---|
| `husky.h/.cpp` | The machines: memory, ports, interrupts, power, pictures, settings and the factory |
| `models.h/.cpp` | The three models and the seven versions of their systems |
| `keyboard.h/.cpp` | Both keyboards |
| `serial.h/.cpp` | A computer on the serial port that sends a file, and what hears the bytes the Husky sends |
| `tests/` | `[husky]`; those marked `[local]` need the firmware |

The banks, ports, first display and keys come from MAME's `husky.cpp` (Nigel Barnes) and `hunter2.cpp` (Barry Rodewald), both
BSD-3-Clause. The chips are [`devices/io/nsc810`](../../devices/io/nsc810/README.md),
[`devices/video/hd61830`](../../devices/video/hd61830/README.md) and
[`devices/rtc/mm58174`](../../devices/rtc/mm58174/README.md).
