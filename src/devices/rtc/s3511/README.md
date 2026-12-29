<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Seiko S-3511A

`S3511` is the clock in some WonderSwan cartridges, behind the 2003's ports, and in some of the Game Boy Advance's. This is the
chip byte by byte: `begin()` takes a command, `read_byte()` and `write_byte()` what follows it. The wires are the cartridge's
business. `clock()` is its crystal of 32,768 Hz; the time goes with the emulated machine and never with the PC's.

After ares @ 620acad1fa `ares/ws/cartridge/rtc.cpp` (ISC) and Seiko's data sheet.

## Open

- How the interrupt line goes with the minute, the steady beat and the alarm is a guess in places, as it is in ares.
