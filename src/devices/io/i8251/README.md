<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 8251A serial interface

Vitrine's own, from Intel's 8251A data sheet: the mode, sync and command writes, the status and its errors, and a
transmitter that takes each character's true time from the transmit clock, with the level of its line. Characters
arrive through `receive()` when the other end says, or as a line, a receive clock at a time, through `receive_clock()`,
which finds the start bit and gives the parity and framing errors.

Used by the NEC PC-98 for its keyboard and its RS-232C port, by the PMD 85 for its cassette, by the Elektronika MS 1502, and by the Compis, whose
keyboard is at the level of the line's bits: `clocks_per_bit()`, `data_bits()` and `parity()` say how the mode divides
them. Synchronous transfer, SYNDET and the receiver's sampling aren't modelled. A framing error comes only with a character
that is given one, and a parity error never.
Used by the NEC PC-98 for its keyboard and its RS-232C port, by the PMD 85 for its cassette, and by the Sega AI
Computer for its tape. Synchronous transfer and SYNDET aren't modelled, and `receive()` gives no parity errors.
