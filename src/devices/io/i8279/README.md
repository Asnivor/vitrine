<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# 8279 keyboard and display interface

Intel's chip that scans a matrix of 64 keys (or sensors) by itself and refreshes a display of 16 digits. The Wren has one
for its keyboard (`cores/wren`).

- `i8279.h`, `i8279.cpp`: `I8279`. Written for Vitrine from the data sheet; nothing is ported.
- Time is the chip's clock input. A row takes 64 clocks after the divider, so a scan of eight takes 5.1 ms at the 100 kHz
  it is meant for, and a key counts after two scans.
- One key at a time, many keys with or without the error of two at once, and the sensor matrix, with eight rows or four.
- `irq()` is up while a key waits, or from a sensor's change until it is acknowledged.
- `display()` is what the lamps' lines would show.
- Not modelled: the strobed input, entry of digits from the right, the display being busy while it is cleared, and the
  display's scan itself.
- Tests: `tests/i8279_tests.cpp`, tag `[i8279]`.
