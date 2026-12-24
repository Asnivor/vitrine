# Heath H-17

The hard-sector disk controller of the H8 (H-17) and the H88 and H89 (H-88-1): a synchronous serial chip (AMI's S2350), a
latch for the drives' wires, and a ROM in the computer that does the rest. Up to three 5.25-inch drives.

- `H17Controller` passes data bits, sixteen clocks of 2.048 MHz each, between the chip and a `HardSectorDisk`, and shows the
  holes going by. Four registers: data, status, sync, and the latch.
- The ROM counts the holes, finds the index hole between two of them, and checks headers and data.
- Bits are taken where the track has them: there is no data separator to lock, and no speed error.
- Every drive steps up to 80 tracks. A disk with fewer has nothing on those past its end.

Written for Vitrine. The registers and flags are described by MAME's H-17 card and S2350 (`src/devices/bus/heathzenith/`
and `src/devices/machine/s2350.cpp`, BSD-3-Clause, Mark Garlanger), used as a description; the timing is what the ROM (Heath
444-19, disassembled) waits for.

Tests: `tests/h17_tests.cpp`, tag `[h17]`: the holes, reading and writing as the ROM does. The core's tests start HDOS and
CP/M from it.
