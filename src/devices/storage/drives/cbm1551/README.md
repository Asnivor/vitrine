<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Commodore 1551

The C16 and Plus/4's parallel disk drive: a 6510T at 2 MHz, 2K of RAM, its 16K DOS ROM (318008-01), the 1541's
mechanism, and the TCBM link: a 6523 TPI in the drive and another in the cable's cartridge, which the computer
reads at $FEF0 (device 8) or $FEC0 (device 9). Much faster than a 1541 on the serial bus.

**Ported from:** plus4emu by Istvan Varga (github.com/istvan-v/plus4emu), `src/vc1551.hpp` and `vc1551.cpp`
(GPL-2.0-or-later): the memory map, the 6510T port's bits (stepper, motor, LED, bit rate; write protect and BYTE READY
in), the TPI's registers, the cable's wiring between the two TPIs, the interrupt timer (8.3 ms), the write-protect
sense inverted for a moment after a disk change. The mechanism is the shared 1541 head
(`../cbm1541/gcr_head.*`: bit-level GCR, SYNC, the speed zones) where plus4emu reads bytes from a D64 buffer.

## The model

- `tick()` is one microsecond: two CPU cycles, 16 of the head's 16 MHz clocks, the interrupt timer.
- BYTE READY (port bit 7) is set as each byte comes off the head (not during SYNC) and cleared by any access to the
  TPI; the byte is on the TPI's port B, SYNC on port C bit 6 (low).
- Port C bit 4 chooses reading (1) or writing (0); writing, port B's output goes onto the disk.

Tests: the C16 core's disk tests (`src/cores/c16/tests`).
