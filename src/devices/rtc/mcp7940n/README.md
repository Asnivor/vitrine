<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MCP7940N

Microchip's I2C clock and calendar with 64 bytes of battery-kept memory. The Commander X16 has one at address &6F, and
its KERNAL keeps the screen mode and the keyboard's layout in that memory.

**Ported from** the Commander X16 emulator's `src/rtc.c` (2-clause BSD, Michael Steil).

**Changed from it:**
- The register number goes up after each byte, as the data sheet has it, round the registers and round the memory.
- The battery bit is bit 3 of the weekday when written as when read (the emulator writes bit 5).
- The time is the machine's, from a moment the machine sets, never the host's.

**Not there:** the alarms, the trimming register and the square wave: they read 0, and nothing on the X16 uses them.

**Tests** (`tests/mcp7940n_tests.cpp`): the carries, twelve-hour time, the memory, a run of bytes, and a state.
