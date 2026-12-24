<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sanyo PHC-25 cassettes (.phc)

The bytes that the PHC-25's BASIC writes with `CSAVE`:

| Bytes | |
|---|---|
| 10 | The kind of file: `A5` a program, `EA` a screen or an array (`CSAVE*`), `D3` another |
| 6 | The name |
| rest | The contents: for a program, its lines, the table of their addresses, and zeros. Some files end with an `FF` that isn't on the tape |

The signal is 1200 baud: a one is two waves of 2400 Hz and a zero one of 1200 Hz, high first. A byte is a zero, eight
bits from the lowest, and four ones. Ones go before the header (the ROM writes ten seconds of them, this reader two and
a half) and between it and the contents, and zeros end the file.

MAME's `src/lib/formats/phc25_cas.cpp` (BSD-3-Clause, Robbbert) documents the layout; the times were checked against the
machine's ROM. No code was taken. The PHC-25 core (`src/cores/phc25/`) plays the files.
