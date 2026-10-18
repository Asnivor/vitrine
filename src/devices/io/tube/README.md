<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Tube ULA

Acorn's Tube: the link between a BBC Micro (the host) and a second processor (the parasite).

**Ported from:** b2 by Tom Seddon (github.com/tom-seddon/b2), `src/beeb/src/tube.cpp`, GPL-3.0.

## The model

Four FIFOs, each with a host side and a parasite side, at registers 0-7 on each side:

| Registers | FIFO | Host to parasite | Parasite to host | Interrupt |
|---|---|---|---|---|
| 0/1 | 1 | 1 byte | 24 bytes (the OS's characters) | Parasite IRQ (I) |
| 2/3 | 2 | 1 byte | 1 byte | — |
| 4/5 | 3 | 1 or 2 bytes (V) | 1 or 2 bytes | Parasite NMI (M): the fast transfers |
| 6/7 | 4 | 1 byte | 1 byte | Host IRQ (Q), parasite IRQ (J) |

- **The status registers** (the even ones) read bit 7 "data available" and bit 6 "not full".
  Register 0 also returns the control flags in bits 0-5.
- **The control flags,** written by the host to register 0: bit 7 set sets the flags in the mask,
  clear clears them. They are Q, I, J, M, V, P (hold the parasite in reset) and T (clear the
  ULA's registers).
- **An empty FIFO** reads the last byte that crossed in that direction.
- **FIFO 3** comes out of reset holding a byte for the host.

The machine maps the host side and steps the parasite (`cores/bbcmicro/second_processor`):
- **The host side** sits at `&FEE0`-`&FEFF`, mirrored every 8 bytes; on the Master only while
  ACCCON's ITU bit picks the external Tube.
- **The parasite side** sits at `&FEF0`-`&FEFF`.
- **The lines:** the host IRQ goes into the host's IRQ line, and the parasite IRQ and NMI to the
  second processor.

## Tests

`tests/tube_ula_tests.cpp`: the FIFOs' flags and contents each way, FIFO 1's 24 bytes, FIFO 3's
one- and two-byte modes and its NMI, the interrupt enables, and the reset. The BBC core's tests boot
a Model B and a Master with the 6502 Second Processor to its banner.
