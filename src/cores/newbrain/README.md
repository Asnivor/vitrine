# Grundy NewBrain

The British home and business computer of 1982, models A and AD. What it does, how it was checked and what is open is in
[`docs/newbrain.md`](../../../docs/newbrain.md).

| File | Contents |
|---|---|
| `newbrain.h/.cpp` | The machine: memory, ports, interrupts, the COP420's wiring, cassettes, settings and the factory |
| `picture.h/.cpp` | The picture's counter and logic: rows that a zero ends, and the graphics after them |
| `line_display.h/.cpp` | The model AD's sixteen characters of fourteen segments |
| `expansion.h` | The expansion interface's memory and its page registers |
| `disk_controller.h/.cpp` | The disk controller: its own Z80's ports, its latches and the memory it sees |
| `serial_printer.h` | What a printer on the serial socket hears |
| `keyboard.h/.cpp` | The matrix, the rows and the legends |
| `tests/` | `[newbrain]`; most need the firmware |

The COP420 is in `src/devices/cpu/cop400/`, the cassette files in `src/devices/storage/tape/formats/newbrain_tape/`.

The wiring follows MAME's NewBrain driver (BSD-3-Clause, Curt Coder) and the measurements in the documents of
github.com/shaeon/newbrain (GPL-3.0-or-later). No code was taken from either.
