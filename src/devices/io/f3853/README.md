<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# F3853

Fairchild's 3853 static memory interface, one of the F8's chips: a timer that counts by 31 clocks through a shift
register's 255 states, one interrupt that is either the timer's or the external line's, and a vector in two registers.
Its part in addressing the memory is in the CPU's class (`src/devices/cpu/f8/`). The VideoBrain
(`src/cores/videobrain/`) has one.

Ported from MAME's `src/devices/machine/f3853.cpp` (BSD-3-Clause, Juergen Buchmueller, Wilbert Pol, hap;
`licenses/MAME-usgames-BSD-3-Clause.txt`).

Not done: the priority line between several of the chips, and the relatives (3851, 3856, 38T56).
