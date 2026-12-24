<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TMS9902

Texas Instruments' UART and interval timer for the TMS9900 family's serial I/O bus. The Powertran Cortex has two.

- Origin: Vitrine's own, from TI's TMS9902 data manual.
- The lines are followed bit by bit. The test mode isn't there, and CTS is taken as tied to RTS.
- Tests: `tests/tms9902_tests.cpp` (`[tms9902]`).
