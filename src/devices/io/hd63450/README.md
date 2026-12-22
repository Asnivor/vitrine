<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Hitachi HD63450 (MC68450) DMA controller

Vitrine's own code, from the register descriptions, error conditions and transfer tables in *Inside X68000* (pp. 25-56). MAME's
`hd63450.cpp` was compared for the X68000's wiring; no code comes from it.

- Four channels: priority, round-robin between equals, one operand a call.
- Byte, word, long and unpacked byte operands; 8-bit ports step by two addresses a byte; byte runs between 16-bit ports are packed.
- Array and linked chaining, the continue bit, halt, software abort.
- Requests: automatic at the limited rate (the GCR's bandwidth) and the maximum rate, external, and external after a first automatic one.
  An external request is a level: a device drops its line when its data is taken.
- Configuration, timing, address, bus and count errors.

Left out: single-address transfers, which are done as dual-address ones; the DONE and abort inputs and the start-pulse output, which the X68000 does not
use; 8-bit packing for a device port, which would save memory cycles but moves the same data.

Used by the Sharp X68000.
