<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TMS9901

Texas Instruments' Programmable Systems Interface for the TMS9900 family's serial I/O bus: interrupts, port pins and an
interval timer. The Myarc Geneve 9640 has one. (The TI-99/4A core has its own, inside its console.)

- Origin: Vitrine's own, from TI's TMS9901 data manual.
- A port stays an output from the first write to it until a reset, as on the chip.
- The interrupt's number (IC0 to IC3) isn't there: the machines that use it have only the request line connected.
- Tests: `tests/tms9901_tests.cpp` (`[tms9901]`).
