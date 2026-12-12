<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MOS 6551 ACIA

The Dragon 64's serial port (`cores/dragon`), with nothing plugged in.

## Origin

After **XRoar**'s `src/mos6551.c` (Ciaran Anscomb, GPL-3.0-or-later), which models the registers only, enough to
satisfy the Dragon 64's ROM: the status register's "transmit data register empty" always set, a programmed reset
on a status write, a status read clearing the IRQ bit. Header-only.

The bytes written to the transmit register are kept in `sent` (room set aside) for an owner that wants them (a
serial printer); nothing is received. Not modelled: the baud rate generator, interrupts, the modem lines.

No tests of its own: the Dragon 64's boot covers what it does.
