<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NEC uPD4990A

The serial calendar of the PC-98 from the VM on: the [uPD1990A](../upd1990a/README.md) with a year, leap years and a
serial command mode (commands of four bits down the data line while C0 to C2 are all high).

The protocol is MAME's `upd1990a.cpp` (BSD-3-Clause) and NEC's data sheet. The time it starts from is given by the host
with `set()`, and only `advance()` moves it. The timing pulse output and the test mode aren't there: nothing on a PC-98 is
connected to them.
