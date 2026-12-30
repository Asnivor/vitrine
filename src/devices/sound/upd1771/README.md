<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC uPD1771C

A microcomputer for sound: 512 words of ROM, 64 bytes of RAM, a timer whose interrupt plays a tone from a wave in the ROM, two noise
counters and a converter of eight bits and a sign. An instruction takes eight clocks. The machine gives it its ROM.

Used by the Super Cassette Vision (`cores/scv`), whose chip is the uPD1771C-017.

**Ported from** MAME's `src/devices/cpu/upd177x/` (BSD-3-Clause, Wilbert Pol), which describes how each instruction was found out.

**Different from MAME:** MIX gives the difference of a tone and a noise with unlike signs the sign of the greater. MAME's rule turns it
round, so that a tone's negative half comes out positive. The 017's own ROM shows which is right: for speech it makes a magnitude of each
sample, reads any byte with the sample's sign for the sake of that sign, and mixes it with no noise.

**Left out**, as in MAME: the interrupts from outside, of the noise and of the clock; STF, MON, JMPA and OFF; port B's directions.

**Tests:** `tests/upd1771_tests.cpp`, and `tests/roms/scv` with a program of our own in it.
