<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Ricoh RP5C01 real-time clock

The MSX2's clock, with 26 nibbles of battery-backed RAM where the MSX2 BIOS keeps its screen settings, the
start-up title and the password. Used by the MSX core (`src/cores/msx`, ports &B4 and &B5).

## Where it comes from

Vitrine's own, written from the register layout in the *MSX2 Technical Handbook* (ASCII): the four blocks of
thirteen 4-bit registers, the mode register (13), the BCD time and calendar digits, the leap-year counter.

## The model

- **The time never comes from the host.** `start()` sets a fixed date and time (the MSX core's `rtc_start` sync
  setting) and `advance()` counts emulated cycles, so a movie or a test repeats exactly.
- **The RAM** (blocks 2 and 3) is the machine's to save: `ram()` gives it to the MSX core, which stores it with
  the cartridges' SRAM.
- The timer enable (mode bit 3) stops and starts the count; register 15's reset bit restarts the divider.

## Tests

`tests/rp5c01_tests.cpp` (`[rp5c01]`): a leap day, and the RAM through a state save and load. The MSX core's
`[msx2]` tests write the RAM from a cartridge and read it back through save RAM.

## Not done

The alarm output, 12-hour mode and the test register.
