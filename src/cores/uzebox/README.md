<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Uzebox

Alec Bourque's 2008 console. The ATmega644 runs the game and its linked kernel from
flash. The board holds the RGB level from port C for every clock until the next change
and finds line and field boundaries from PB0. Timer 2's compare writes drive the audio.
Port A shifts two SNES controllers. The SD socket in `sd.cpp` takes a byte-addressed card
image through the shared disk image slot. No boot ROM is required.

The processor is [a shared device](../../devices/cpu/avr8/README.md).
See [the machine notes](../../../docs/uzebox.md) for timing, sources and test results.
