<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Signetics 2661

`Scn2661` is Signetics' serial port with its own baud rate generator, as in the Zenith Z-100.

- **Whole characters.** `clock()` counts BRCLK (4.9152 MHz). A character takes its start, data, parity and stop bits' time
  at the speed of rate set B (the 2661-2); then `take_sent()` gives it once. `receive()` takes what arrives.
- **Local loopback**, which sends the transmitter's characters to the receiver.
- **Pins.** TxRDY and RxRDY, RTS and DTR. CTS, DCD and DSR are always active.

Written for Vitrine from Signetics' data sheet; nothing is ported.

Not modelled: the synchronous modes, echo and remote loopback, breaks, parity and framing errors, external clocks, and rate
sets A and C.

Tests: `tests/scn2661_tests.cpp` (`[scn2661]`).
