<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# PCD8572

The Philips PCD8572: a 128-byte EEPROM on an I²C bus. It holds the BBC Master Compact's settings, as the
Master 128's CMOS RAM does its (`*CONFIGURE`).

**Ported from:** b2 by Tom Seddon (github.com/tom-seddon/b2), `src/beeb/src/PCD8572.cpp`, GPL-3.0. b2
in turn follows B-Em's `compactcmos.c` and the PCD8572 datasheet.

## The model

- **The bus:** the machine drives the clock and data lines and calls `update()` when either changes.
  `data_output()` is the data line as the chip leaves it. It pulls it low to acknowledge, and drives
  it bit by bit while sending.
- **A transfer:**
  - A START (data falling while the clock is high) begins it, and a STOP (data rising) ends it.
  - The slave address is &A0; its low bit is the direction, and other addresses are ignored.
  - A write gives the word address, then bytes, each acknowledged, the address stepping on.
  - A read sends from the current address while the master acknowledges each byte.
  - Addresses wrap at 128.
- **Not modelled:** a write's erase-and-program time. It takes effect at once, as in b2.
- **One difference from b2:** the chip lets go of the data line after its acknowledge clock and after
  the eighth bit it sends, as the datasheet says. b2 keeps it low until the next bit it sends, so
  a later "no acknowledge" would read as an acknowledge. MOS 5.10 reads the line only where both agree.
- **And a fix to b2:** in a sequential read the chip takes the master's acknowledge while the clock is
  high, and b2 counted that clock's falling edge as the next byte's first bit, so the second byte came
  out a bit late. Only a clock that carried a bit moves on now. MOS 5.10 reads a byte per transfer and
  never met it.

## On the Compact

On the system VIA's port B, PB5 is the clock and PB4 the data. The chip sees them when the port changes,
and its output goes back onto PB4 for the VIA to read. The Compact has no joystick fire buttons there.

The contents are the machine's battery-backed memory (`emu::SaveRam`): the host keeps them between
sessions. The defaults are b2's, with &B0 at byte 127 marking them valid for MOS 5.10.

## Tests

`tests/pcd8572_tests.cpp` bit-bangs the bus as a master: writes, reads back, acknowledges, a foreign
address, the wrap at 128.
