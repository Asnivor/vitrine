<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MC6854

Motorola's advanced data-link controller (ADLC), which sends and receives HDLC frames. The Polycorp Poly's network is a
loop of them.

- Origin: Vitrine's own, from Motorola's data sheet and what the Poly's programs do with the chip.
- It works by the byte: the machine passes one `Symbol` each eight bits of the line's clock.
- Not modelled: the check bytes' values, words of other lengths than eight bits, addresses and control fields of more
  than a byte, the DMA lines and the modem's inputs.
- Tests: `tests/mc6854_tests.cpp` (`[mc6854]`).
