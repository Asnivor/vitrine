<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Zilog Z8530 SCC

The Serial Communications Controller of the Sharp X68000 (its mouse is on channel B), the Macintosh (the mouse's moves are
edges on the two DCD pins), the Apple IIGS and the Atari Mega STE. Three chips written side by side for those were joined into this one on
2026-12-22.

- Two channels, each with a transmitter, a receiver with three bytes of buffer, a baud rate generator from PCLK or RTxC,
  and external/status interrupts with the zero count's.
- The interrupts' order, the vector with the status in it (high or low), RR0's external bits held from the interrupt until
  they are reset, and a second edge's interrupt after it.
- The acknowledge cycle and what is in service, for a machine that has the cycle (the X68000).
- An overrun goes with the byte that was written over: RR1 shows it when that byte is the next to be read, and then until
  an error reset.
- Local loopback, automatic echo, and the /W//REQ line as a transfer request (the Macintosh polls it while the disk runs).
- One register pointer for both channels.
- Run lazily: `next_event()` says when it next changes by itself. Bytes are whole: one arrives when its last bit would have.

## Origin

Vitrine's own, from Zilog's "SCC/ESCC User's Manual" (UM010903) and the register descriptions in *Inside X68000*.

## Not modelled

- SDLC reception and the CRC. Transmission runs to its end-of-frame states.
- The DPLL (it runs as with an idle line), break, parity checking, /SYNC as an input, and the receive buffer's lock after a
  special condition in the modes that have it.
- Nothing listens to what is sent: `sent()` and `last_sent()` say how much, and what was last.

## Tests

`tests/z8530_tests.cpp`, tag `[z8530]`.
