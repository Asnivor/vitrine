<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HP 82937A HP-IB interface

The Series 80's HP-IB interface, a module for the HP-85 and built into the HP-86B and 87: an 8049 running HP's own
program (1820-2437, the firmware `hp85.hpib`) and HP's 1MB5 "translator" chip between it and the computer. `Hp82937`
holds the 8049 (`devices::Mcs48`), the translator's registers and flags, the latch and the cable's drivers, with a
disk unit (`storage/drives/hp_amigo`) at the cable's other end.

Ported from MAME's `src/devices/bus/hp80_io/82937.cpp` and `src/devices/machine/1mb5.cpp` (BSD-3-Clause, F. Ulivi):
the translator's two registers each way, its interrupt and halt, the wiring of the 8049's ports to the cable.

Not here: other parties on the cable than the one disk unit (printers, plotters, instruments), the switches as
settings (the address is 21 and the interface is system controller, as it leaves the factory), and more than one
interface in a machine.

Tests: the HP-86B's in `src/cores/hp85/tests` (with HP's program), and the test ROM's 8049 program
(`tests/roms/hp85/hpib.asm`), which answers the computer through the translator.
