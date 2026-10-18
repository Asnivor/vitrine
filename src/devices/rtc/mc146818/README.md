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
