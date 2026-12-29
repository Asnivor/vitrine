<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple Cuda

The microcontroller that followed the Egret (`../egret/`) in the Macintoshes from 1993, and that the Pippin has: a 68HC05E1
(`cpu/m68hc05/`) with Apple's program. It runs the Desktop Bus bit by bit and an I2C bus, keeps the time and 256 bytes of
parameter RAM, talks to the computer through its VIA's shift register and three handshake lines, and holds the processor in
reset until it is ready.

This runs Apple's ROM (341S0060), so every command is the real one. The devices on the Desktop Bus are those of
`io/adb_gs/`, on the wire; the chips on the I2C bus are the machine's.

The program clears its RAM as it starts. On the real board that happens only when the battery is changed, so the clock and
the parameter RAM are kept aside at power-on and put back as it lets the processor go, as with the Egret.

**Ported from** MAME's `src/mame/apple/cuda.cpp` (BSD-3-Clause, R. Belmont): what is on each pin.

**Left out:** switching the power off.

**Tests:** `tests/cuda_tests.cpp`. They need the ROM, and are skipped without it.
