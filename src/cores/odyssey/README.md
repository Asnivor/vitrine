<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Magnavox Odyssey

The four spot generators, jumper cards, flip-flops and crowbar in circuit.cpp follow the
Magnavox 6500 service sheets. Odyssey clocks the TV one sample at a time and advances
the capacitor voltages once per scanline. overlay.cpp draws the optional plastic sheets
after the rifle has seen the screen. No ROMs, CPU, sound generator or file media.

[Calculations, controls, model differences and limits](../../../docs/odyssey.md).
Run vitrine_tests with the [odyssey] filter.
