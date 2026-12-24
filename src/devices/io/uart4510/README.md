<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# CSG 4510 UART

The serial port inside the Commodore 65's processor chip: data, status, control, a sixteen-bit divider of the 7.16 MHz
clock, and two interrupts that go to IRQ or NMI.

- **Origin:** Vitrine's own, from Commodore's "C64DX System Specification" (1991), section 2.3.6.
- **Used by:** `src/cores/c65`.
- **Not modelled:** the synchronous modes, and the IDLE bit's wait for ten marks. The bits are there to read and write.
- **Tests:** `tests/uart4510_tests.cpp`, a transmitter wired to its own receiver.
