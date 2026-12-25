<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Macintosh power manager

The power manager of the Macintosh Portable and the PowerBook 100: a Mitsubishi M50753 microcontroller
(`devices/cpu/m740`) running Apple's own program, `pmuv1.bin` (6 KB, local only). It keeps the time and the parameter
RAM, runs the Desktop Bus with the trackball and keyboard on it, reads the battery, switches the power of the other
chips and the display, and holds the processor in reset while the computer sleeps.

Used by `cores/mac` (`portable_mac.cpp`).

**Ported from** MAME's `src/mame/apple/macprtb.cpp` (BSD-3-Clause, R. Belmont): which pin is which.

**Read from the program itself**, where MAME has nothing or differs:

- Port 1's bit 2 stops the microcontroller's clock until the next 60.15 Hz tick. The loop for sleep pulses it and then
  counts a tick at every pass without looking whether one has come: without the stop the clock gains about three minutes
  a second in sleep.
- The Desktop Bus's output is through an inverting driver.
- The seconds since 1904 are at 25h to 28h of its RAM, the parameter RAM is in it too, and the program clears both when
  its checksum is wrong. So a time given with `set_seconds` is put in when the program first switches the computer on.

**The battery** always reads full and the charger is always plugged in. The lid is always open.

**Its RAM** is the save data: the battery keeps it.

**Tests:** `tests/mac_pmu_tests.cpp`, with two small programs of our own in place of Apple's; `[mac]` has the rest.
