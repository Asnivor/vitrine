<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HP 1MA6 tape controller and DC100 drive

The HP-85's tape unit: the controller chip's two registers and the drive it runs. The HP-85's ROM moves every byte
itself, counts tachometer ticks and looks for gaps, so the unit models the tape's motion (10 and 60 inches a second,
1200 inches a second each second of acceleration), the holes, the gaps and the bits under the head.

Ported from MAME's `src/devices/machine/1ma6.cpp` and `hp_dc100_tape.cpp` (BSD-3-Clause, F. Ulivi): the registers, the
controller's states and the order in which bits are read and written. The motion is ours: whole numbers stepped with
the processor's clock instead of floating point and timers, so that a run is the same on every host.

The cartridge is an `HtiTape` (`../formats/hti/`) that the machine owns.

Not here: stalls and over-current (the status bits stay clear), and the size of the holes, which the service ROM's
hole test measures.

Tests: `tests/hp1ma6_tests.cpp` (`[hp1ma6]`).
