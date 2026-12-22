<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Z8530 (as a Macintosh uses it)

Zilog's Serial Communications Controller. **This is to be joined with the Z8530 written for the X68000 when both
branches are merged:** the folder's name keeps the two apart until then.

- Two channels, each with a transmitter, a receiver with three bytes of buffer, a baud rate generator, and
  external/status interrupts. A Macintosh's mouse moves are edges on the two DCD pins.
- The interrupts' order, vector and vector-includes-status, RR0's external bits held from the interrupt until they are
  reset, and a second edge's interrupt after it.
- Local loopback, and the /W//REQ line as a transfer request (the Macintosh polls it while the disk runs).
- Run lazily: `next_event()` says when it next changes by itself.

## Origin

Vitrine's own, from Zilog's "SCC/ESCC User's Manual" (UM010903).

## Not modelled

- SDLC reception and the CRC: LocalTalk has nobody to talk to. Transmission runs to its end-of-frame states.
- The DPLL, the automatic echo, and /SYNC as an input.
- /INTACK cycles (a Macintosh uses autovectors) and the interrupt-under-service bits.

## Tests

`tests/z8530mac_tests.cpp`, tag `[z8530mac]`.
