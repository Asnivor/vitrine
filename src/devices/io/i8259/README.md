<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 8259A interrupt controller

The interrupt controller of the IBM PC family, the PC-98 and the FM Towns, alone or as a master with slaves. Written
afresh from Intel's data sheet and its application note AP-59.

All of it is there: edge and level triggering, the 8086 and 8080 acknowledge sequences, fully nested, special fully
nested and special mask modes, automatic and rotating end of interrupt, polling, and the default answer on IR7 when a
request goes away before it is acknowledged.

The machine passes each INTA pulse on by hand (see `i8259.h`), so a cascade costs nothing where there is none. ICW1
clears the in-service register, which the data sheet doesn't say but software depends on.

Not modelled: buffered mode, which only changes a pin.

Tests: `tests/i8259_tests.cpp`.
