<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple Egret

The microcontroller that the Macintosh LC, LC II and several later ones have in place of the older clock chip and Desktop
Bus transceiver: a 68HC05E1 (`cpu/m68hc05/`) with Apple's program. It runs the Desktop Bus bit by bit, keeps the time and
256 bytes of parameter RAM, sends the volume to the DFAC, talks to the computer through its VIA's shift register and two
handshake lines, and holds the 680x0 in reset until it is ready.

This runs Apple's ROM (341S0850), so every command is the real one. The keyboard and mouse are those of `io/adb_gs/`, on
the wire.

The program clears its RAM as it starts, which on the real board happens only when the battery is changed. So the clock
and the parameter RAM are kept aside at power-on, and put back as it lets the processor go (MAME's way).

**Ported from** MAME's `src/mame/apple/egret.cpp` (BSD-3-Clause, R. Belmont).

**Left out:** soft power, which the LC doesn't have.

**Tests:** `tests/egret_tests.cpp`. They need the ROM, and are skipped without it.
