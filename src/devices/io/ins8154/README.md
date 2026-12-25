<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# INS8154

National Semiconductor's INS8154 "N-channel 128-by-8 bit RAM input/output": 128 bytes of RAM and two 8-bit
ports. Acorn's 6502 board has one or two of them (`src/cores/acornsys/`).

## What it does

- **RAM**, 128 bytes, when M/IO is high.
- **Port A and port B** (`0x20`, `0x21`), with a direction register each (`0x22`, `0x23`; a 1 makes the bit
  an output). Reading a port gives the latch for the outputs and the pins for the inputs.
- **Single bits** (`0x00`-`0x1F`):
  - address bits 0 to 2 choose the bit, and bit 3 the port;
  - a write sets the output bit when address bit 4 is set, and else clears it;
  - a read gives the bit on data bit 7.
- **The mode register** (`0x24`) is kept, but the strobed modes that it chooses on port A aren't there.
  Nothing on the Acorn boards uses them.

## Origin

Vitrine's own, from the chip's documented registers and the ways that Acorn's System 1 manuals and monitor use them.
