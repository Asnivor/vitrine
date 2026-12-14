# MC146818

The Motorola MC146818 real-time clock and 50 bytes of battery-backed RAM: the BBC Master 128's CMOS.

## Origin

b2 by Tom Seddon (github.com/tom-seddon/b2), `src/beeb/src/MC146818.cpp`, GPL-3.0:
- BCD or binary counting (register B's DM bit), 12- or 24-hour;
- register A's update-in-progress bit, C and D read-only;
- reading D sets VRT (the battery is good);
- the calendar's month lengths and leap years.

## In Vitrine

- **The clock runs on the machine's time:** `tick()` once a microsecond, a second per million.
- **It starts from a fixed moment:** 1986-01-01 00:00:00 (the Master 128's launch year), not the
  host's clock, so a movie's clock reads the same on every run.
- **The RAM** is set by the machine to its model's defaults (`set_ram`). It is part of the state.
  Keeping it between sessions, as the battery does, is the host's job.

## Not modelled

- The periodic, alarm and update-ended interrupts (the Master doesn't wire IRQ).
- The square-wave output.

## Tests and known gaps

`tests/mc146818_tests.cpp` (`[mc146818]`): the time and date in binary and BCD, 12- and 24-hour, the SET bit
holding the update, the leap-day rollover, register C and D's reads, the battery RAM and the savestate.

- **12-hour mode was off by one** until 2026-12-14 (3 PM read back as 4, midnight as 1); fixed to the datasheet's
  1-12 with bit 7 for PM, found by the new tests. The BBC Master runs the clock in 24-hour mode, so it never showed.
- **Not modelled:** register A's update-in-progress bit and register C's periodic, alarm and update-ended flags
  (and so the IRQ). The datasheet case is in the tests, tagged `[!mayfail]`. Nothing that uses the chip reads them yet.
