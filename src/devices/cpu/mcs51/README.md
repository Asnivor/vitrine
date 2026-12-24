<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Intel MCS-51 (8051, 8031)

`Mcs51<Link>`: the microcontroller with 128 bytes of RAM, whose ROM is inside (8051) or outside (8031). The RM Nimbus has
an 8031 as its peripheral controller.

Vitrine's own, from Intel's MCS-51 User's Manual, in the manner of `cpu/mcs48`. All instructions with their cycle
counts, the bit space, both timers in all modes, the five interrupts with their two priorities, and the serial port in
whole characters in its four modes.

Not done: the 8052's third timer and upper RAM, program memory at the EA pin's choice, power-down mode, and the bits of
a serial character on P3's pins.
