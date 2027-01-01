<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MOS 6551 ACIA

The Dragon 64's serial port (`cores/dragon`), with nothing plugged in.

## Origin

After **XRoar**'s `src/mos6551.c` (Ciaran Anscomb, GPL-3.0-or-later), which models the registers only, enough to
satisfy the Dragon 64's ROM: the status register's "transmit data register empty" always set, a programmed reset
on a status write, a status read clearing the IRQ bit. Header-only.

The bytes written to the transmit register are kept in `sent` (room set aside) for an owner that wants them (a
serial printer). DCD, DSR and CTS are set by the machine. Not modelled: the baud rate generator and
the transmitter's interrupt.

A machine with something on the line calls `receive()` (the Corvus Concept's keyboard, `cores/concept`): the
character waits in the receive register with "receive register full" set, and `irq()` is up until the status is read,
unless the command register has the receiver's interrupt off. With DTR off nothing is received; a character that
comes before the last was read is lost, with the overrun bit set. This part is Vitrine's own, from the data sheet.

A programmed reset leaves 02 in the command register's low bits, or 00 if the owner asks for it: Apple's Confidence
Program for the Apple III reports a fault unless it reads 00.

No tests of its own: the Dragon 64's boot covers what it does.
