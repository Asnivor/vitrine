<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# INS8250, 16450 and 16550A serial ports

`Ins8250` is National Semiconductor's asynchronous receiver-transmitter: the 8250 of the PC's and XT's cards, the AT's 16450,
the 16550A of later machines, and the first 16550, whose FIFOs didn't work and which says so.

- **Whole characters.** The chip counts its crystal's clocks (`clock()`), and a character takes its start, data, parity and
  stop bits' time. The machine takes what is sent (`take_sent()`) and hands over what arrives (`receive()`, with the
  errors the line gave it). `next_event()` says how long the machine can leave it alone.
- **Interrupts** by the data sheet's priorities. The PC's cards connect the pin only while OUT2 is active: the machine
  looks at `interrupt() && out2()`.
- **FIFOs**: the trigger levels, the time-out after four characters' time, errors kept with their character.
- **Loopback**, with which every BIOS and driver tests the chip.

Written for Vitrine from National's data sheets (INS8250, NS16450, NS16550A); nothing is ported.

Not modelled: the DMA pins of the 16550A (no PC connects them), stick parity (the parity bit isn't handed on), the wait of
up to a character before the 16550A's transmitter interrupt after a single character, and the interrupt faults of the first
8250, which IBM's BIOS works round.

Tests: `tests/ins8250_tests.cpp` (`[ins8250]`).
