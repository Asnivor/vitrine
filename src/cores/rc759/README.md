<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# RC759 Piccoline

`rc759.cpp` is the machine, `keyboard.cpp` the keys and the processor that scans them, and `video.cpp` what the board makes of
the display chip's characters, and how the chip and the CPU share the bus. The ports, the ROMs' digests and the keys' numbers
are derived from MAME's `rc759` driver (Dirk Best), the rest comes from Regnecentralen's manuals. The display chip is
`devices/video/i82730`, and the 80186 with its own peripherals the shared `cores/shared/i80186_unit.h`.
The cassette transport is `cores/shared/cassette.h`, driven by PPI port C and timer 0.
[`docs/rc759.md`](../../../docs/rc759.md) has the hardware and what is open.
