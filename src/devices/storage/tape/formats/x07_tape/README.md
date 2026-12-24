<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Canon X-07 cassettes (.cas, .k7)

The bytes that the X-07's BASIC writes with `CSAVE`:

| Bytes | |
|---|---|
| 10 | `D3` |
| 6 | The name, ended by zeros |
| rest | The program's lines, and the zeros that end it |

The signal is 1200 baud: a one is two waves of 2400 Hz and a zero one of 1200 Hz. A byte is a zero, eight bits from the lowest and
three ones. Ones go before the header, between it and the program, and after that.

MAME's `src/lib/formats/x07_cas.cpp` (BSD-3-Clause, Sandro Ronco) documents the layout, and the ROM writes the same. No code was
taken. The X-07 core (`src/cores/x07/`) plays the files. A PC-8801's `CSAVE` files start alike, so the bytes alone don't tell.
