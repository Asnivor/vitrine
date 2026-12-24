<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Polycorp Poly

The Poly-1, the Poly-2 and Polycorp's development Poly, with the Proteus, the server whose disks they share.

| File | What it is |
|---|---|
| `poly1.*` | The Poly: its two modes, memory map, ports and models |
| `picture.*` | Two teletext and two graphics pages, one over another or mixed |
| `keyboard.*` | The keys and the codes of the Poly 1 and the Poly 2 |
| `proteus.*` | The server: a second 6809, its disks and the network's clock |
| `disks.*` | What the disk controller needs for 8-inch and for 5.25-inch drives |

- Origin: Vitrine's own, from Polycorp's *Poly-1 Technical Manual* and *Proteus Technical Manual*, MAME's driver (Robbbert
  and Nigel Barnes, BSD-3-Clause) and the listings of the Poly Preservation Project (Andrew Trotman).
- Not there: the Proteus's Z80 and with it CP/M, more than one Poly on the network, the serial port's cassette interface.
- Tests: `tests/poly1_tests.cpp` (`[poly1]`).
