<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# DS17887

Dallas's DS17887: an MC146818-compatible real-time clock with 114 bytes of RAM in bank 0, and in bank 1 the extended
registers and 8K of extended RAM. The SAM Coupé's "Dallas clock" (port &EF with &FE or &FF in the port's high
byte).

**Written from:** Dallas's DS17885/DS17887 datasheet (the two banks, the extended register map, burst mode), with
SimCoupe's `Base/Clock.cpp` (GPL-2.0-or-later, Simon Owen) read for how the SAM wires it and the values it reports
(the model byte &78, the serial number 11 22 33 44 55 66). Vitrine's own code, on Vitrine's MC146818 (`../mc146818`,
derived from b2) for the clock itself.

## The model

- **Registers &00-&3F** are the MC146818's in either bank: the time and date (BCD or binary, 12- or 24-hour), the
  control registers A to D, and 50 bytes of RAM.
- **Register A's DV0** (bit 4) picks the bank for &40-&7F.
- **Bank 0, &40-&7F:** 64 more bytes of RAM.
- **Bank 1, &40-&7F:** the model byte (&78), the serial number (&41-&46) and its CRC (&47, Dallas's x^8 + x^5 + x^4
  + 1 over the seven bytes), all read-only; the century (&48, two BCD digits, kept as written: the clock doesn't
  carry into it); the date alarm and extended controls A and B (&49, &4A, &4B, kept); the extended RAM's address
  (&50, &51) and data (&53). With control A's BME (bit 5) set the address counts on after each access. Beyond the 8K
  a read gives &FF and a write is lost. Other registers read &FF.
- **Deterministic:** it starts at 1990-01-01 00:00:00 (century 19, a Monday) and counts the machine's
  microseconds, never the host's clock. Nothing is kept between runs: the battery's RAM starts empty.
- **Not modelled:** the alarms and interrupts, the square-wave output, the kickstart and power-control functions,
  the RAM clear input.

## Tests

`tests/ds17887_tests.cpp`: the clock's start and count, bank 0's upper RAM, bank 1's ROM registers (the CRC
checked), the century, the extended RAM with and without burst mode and past its end, and a state carried over.
