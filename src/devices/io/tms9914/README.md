<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TMS9914A

Texas Instruments' controller, talker and listener for HP-IB (IEEE 488), as the HP 150 uses it. Derived from MAME's
`tms9914` (F. Ulivi), which follows the state diagrams of the data manual.

The machine gives it the time with `run_to()` and the other parties' lines with `update()`. The lines are the ones of
`storage/drives/hp_amigo/hpib_lines.h`, low when asserted.

Not here: the trigger commands' output pin and the faster settling times.

Tests: `tests/tms9914_tests.cpp` (`[tms9914]`), two chips and a disk unit on one cable.
