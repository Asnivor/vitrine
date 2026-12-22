<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple 343-0042 clock

The clock chip of the Apple IIGS and the Macintosh: seconds since 1 January 1904 and 256 bytes of battery RAM, over a
serial bus. The IIGS's VGC does the shifting, so this class takes whole bytes; a Macintosh, which clocks the bits itself,
would put a shift register in front of it.

The machine calls `tick()` once a second of its own time; there is no wall clock. The date it starts from and the
battery RAM's contents are the machine's business.

**Ported from** MAME's `src/devices/machine/macrtc.cpp` (BSD-3-Clause, R. Belmont): the commands and registers.

**Different from MAME:** the write-protect bit also covers the extended RAM.

**Left out:** the test register, and the older 343-0040 with its 20 bytes.

**Tests:** `tests/apple_rtc_tests.cpp`.
