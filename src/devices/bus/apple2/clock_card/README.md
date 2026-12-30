<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Clock card

A clock for the Apple II to the IIe, in slot 5. ProDOS has a driver for one card only, Thunderware's ThunderClock Plus, and fits
it by itself when it finds one. This card has the ThunderClock's chip, NEC's µPD1990A
([its README](../../../io/upd1990a/README.md)), and a program of our own in place of Thunderware's ROM, with as much in it as
ProDOS calls. Files get their dates, and programs that would ask for the date don't.

## How it works

`firmware.asm` is the 256 bytes at $C500. ProDOS knows the card by its bytes 0, 2, 4 and 6 (*ProDOS 8 Technical Reference
Manual*, 6.1). It calls $C50B and then $C508, which puts `MM,WW,DD,HH,MM,SS` at $0200. In BASIC `IN#5` and
`INPUT M,W,D,H,N,S` read the same line.

A write to $C0D0 sets the chip's pins: bit 0 the data, bit 1 the clock, bit 2 the strobe, bits 3 to 5 the command. Bit 7 of a
read is the data out.

The chip doesn't count years. ProDOS works the year out from the weekday, with a table of a few years in each version of ProDOS,
so an old version shows a recent date in the wrong year, as it did with the real card.

## Not done

The ThunderClock's interrupts, its other forms of the date, setting the clock through its ROM, and its X-10 sender. Programs
that call those parts of its ROM won't work.

## Tests

`tests/clock_card_tests.cpp` runs the firmware on a 6502.
