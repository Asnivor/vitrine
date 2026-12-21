<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Commodore serial-bus printer

A printer on the Commodore serial (IEC) bus, as device 4 (an MPS-801 or a 1525): a listener that takes the bytes sent
to it and hands them on as the printer's input. It does not draw a page; the bytes go to a file through the host's
`emu::Printer` service. The C64 uses it (the sync setting "Printer").

**Written from:** the serial bus protocol as Commodore's documents describe it (the Programmer's Reference Guide's
serial bus chapter: ATN, the ready-to-send and ready-for-data handshake, EOI by a 200 µs delay acknowledged with a
60 µs pulse, eight bits least significant first valid while CLK is released, the frame acknowledge), and the commands
the KERNAL sends (LISTEN 0x20+device, UNLISTEN 0x3F, TALK 0x40+device, UNTALK 0x5F, and the secondary addresses
0x60 DATA, 0xE0 CLOSE, 0xF0 OPEN). Vitrine's own code.

## What it does

- **ATN pulled:** it pulls DATA (present) and takes the bytes that follow as commands.
- **A LISTEN to its device number** makes it the listener. After ATN is released it keeps DATA pulled and takes data
  bytes; any other device's LISTEN, a TALK or an UNLISTEN, and it lets go of the bus until the next ATN.
- **Printed:** the data bytes after a LISTEN, or after a DATA secondary address (0x60 + channel). The KERNAL sends
  no secondary address for a file opened without one (`OPEN 4,4`): the data follows the LISTEN. An OPEN's file
  name (after 0xF0 + channel) is not printed, nor is anything sent under ATN. The channel (0 upper case and
  graphics, 7 lower case on an MPS-801) is not interpreted: the bytes are passed on as sent, PETSCII.
- **Timing** is counted in ticks of the caller's clock, about a microsecond (the C64 ticks it once a cycle).
- `printed()` is output only, cleared by the machine as a frame starts, and never part of the state; the protocol's
  state (phase, lines, shift register, timer, addressing) is.

## Not done

- No page: the printer's own character set, graphics mode and line feeds are not rendered.
- It never talks: a TALK to device 4 is not answered (the KERNAL reports DEVICE NOT PRESENT, as for no device).

## Tests

`tests/cbm_serial_printer_tests.cpp`: a hand-driven talker, at the KERNAL's pace, opens a file (the name not printed),
prints "HI" with EOI on the last byte, and a byte for device 8 passes it by; the state round-trips. The C64's own test
(`src/cores/c64/tests/c64_disk_tests.cpp`) prints with `OPEN4,4:PRINT#4,"HI":CLOSE4` through Commodore's KERNAL
(local), with and without a 1541 on the bus.
