<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Z80 PIO (Z8420)

The Zilog Z80 PIO's two ports, their four modes (output, input, bidirectional on A, bit control), the ready/strobe
handshake, and its Z80 daisy-chain interrupt logic.

- `z80pio.h`, `z80pio.cpp`.
- Ported from MAME `src/devices/machine/z80pio.cpp` and `z80pio.h`, copyright-holder Curt Coder, licence
  BSD-3-Clause. Vitrine's version replaces MAME's device framework with plain callbacks
  (`int_callback`, `in_pa`/`in_pb`, `out_pa`/`out_pb`, `out_ardy`/`out_brdy`) and exposes the daisy chain as
  `interrupt_request()`, `ieo()`, `acknowledge()` and `reti()`; the register and handshake behaviour is the same.
- The machine supplies the ports' pins through the callbacks and reads/writes registers with either the standard
  order (C/D on address bit 1, B/A on bit 0) or the alternate one (C/D on bit 0, B/A on bit 1), as the system
  wires the chip's B/A and C/D pins.
- `strobes_without_ready`: a strobe takes data in even when the CPU hasn't read the last, for machines that use one only
  as an edge interrupt (the KC 87's tape). Off unless the machine sets it.
- Tests: `tests/z80pio_tests.cpp`, tag `[z80pio]`.
