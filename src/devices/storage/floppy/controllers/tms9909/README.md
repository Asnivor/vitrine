<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TMS9909

Texas Instruments' floppy disk controller of 1981 for the TMS9900 family, made for a very short time. It is told the
format with every command: the marks' data and clock bits, the bytes of a sector's ID, the gaps. The Powertran Cortex
has one, with a TMS9911 for its data.

- Origin: Vitrine's own, from TI's preliminary data manual.
- It works on the drives' cells: FM at 125 kbit/s and MFM at 250 kbit/s, reading, writing and formatting soft sectors.
- Not modelled: hard sectors, the unformatted read, M2FM, precompensation, and the rates of 8-inch drives.
- Tests: `tests/tms9909_tests.cpp` (`[tms9909]`).
