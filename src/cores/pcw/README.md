<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Amstrad PCW core

The Amstrad PCW (core id `pcw`): the PCW8256, PCW8512, PCW9512, PCW9256 and PCW9512+. The design, the research and
the status are in [`docs/pcw.md`](../../../docs/pcw.md).

- `pcw.cpp`: the machine: the Z80 and the gate array (the paging, the roller RAM and the screen, the 300 Hz
  counter and its interrupt, the system control commands, the beeper), the uPD765 with its interrupt on INT or NMI
  and its terminal count, the drives, the joystick interfaces, the monitor, the services and the factory.
- `keyboard.*`: the keyboard matrix as its 8048 scans it, and the on-screen keyboard.
- `printer.*`: the 8256/8512's printer controller, an 8041 running its own ROM, with MAME's model of the printer's
  steppers and pins.
- `tests/pcw_tests.cpp`: CP/M boots on every model and answers a typed command; the keyboard controller's bytes;
  determinism and states; games boot.

It brought these shared pieces:
- the MCS-48 CPU (8048 and the UPI-41), `src/devices/cpu/mcs48`, which runs the keyboard's and the printer's ROMs;
- the uPD765's TC input (`Upd765::terminal_count()`).

Ported from MAME's PCW driver (GPL-2.0-or-later, Kevin Thacker): the wiring and the behaviour named in each file's
header. The MCS-48 is Vitrine's own, from Intel's manuals.
