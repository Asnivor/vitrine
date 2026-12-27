<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MK3870 timer

The timer and interrupt control of Mostek's MK3870 (Fairchild's 38T56 has the same), an F8 in one chip. Its processor is
`src/devices/cpu/f8/`. VTech's Game Machine (`src/cores/gamemachine/`) has one.

Written for Vitrine from section 5 of the 3870's technical manual (Mostek, 3870/F8 Microcomputer Data Book, 1981).

- It counts down by 2, 5, 10, 20, 40, 100 or 200 clocks. From 1 it goes to the value last written, and asks for an interrupt.
- A request is kept while interrupts are off, until it is taken or the timer is written again.

Not done: what the external interrupt's pin does (its interrupt, and counting or measuring its pulses).
