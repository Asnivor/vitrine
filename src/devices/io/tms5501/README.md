<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# TMS5501

Texas Instruments' TMS5501 multifunction input/output controller, an 8080's companion: a serial port, eight inputs,
eight outputs, five interval timers of 128 clocks a count, and an interrupt controller with a mask that puts the RST
instructions on the bus. The Compucolor II (`src/cores/compucolor/`) has one, and drives its disks through the serial
port.
instructions on the bus. The Compucolor II (`src/cores/compucolor/`) drives its disks through the serial port; the DAI
(`src/cores/dai/`) reads its keyboard and takes its picture's interrupt through the inputs.

## Origin

Ported from MAME's `src/devices/machine/tms5501.cpp` (BSD-3-Clause, Curt Coder;
`licenses/MAME-usgames-BSD-3-Clause.txt`). It is driven by the times of its events, not by timers of the host.

## Not done

- Input 7's interrupt, which takes timer 5's place: with the command bit set, timer 5 doesn't interrupt, and the input
  doesn't either. No machine here connects it.
- The second test bit. The first gives the serial port eight times its rate, which the Compucolor's disks use; whether
  it speeds up the timers too isn't known, and here it doesn't, as in MAME.
