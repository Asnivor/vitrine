<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# F8

Fairchild's F8: the 3850 CPU together with the program and data counters that its memory chips keep. `F8<Link>` runs one
instruction a step, and counts its clocks: four to a short bus cycle, six to a long one. A machine can ask how far into
the step an access is (`elapsed()`) and make the CPU wait (`hold()`), as the VideoBrain's video chip does.

`F8Disassembly` is in Fairchild's notation. The timer and the interrupts are in the 3853 (`src/devices/io/f3853/`).

## Origin

Ported from MAME's `src/devices/cpu/f8/f8.cpp` and `f8dasm.cpp` (BSD-3-Clause, Juergen Buchmueller;
`licenses/MAME-usgames-BSD-3-Clause.txt`).

## Not done

- A 3851 or 3856 has no second data counter, so XDC should leave its copy alone. Machines with one of those as well as a
  3853 would need a copy of the counters for each chip.
