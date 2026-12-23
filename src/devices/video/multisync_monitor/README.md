# multisync_monitor

A monitor's scanning ranges and its timebase a frame at a time: whether a signal's line and field rates are
within what the monitor takes, and the blank while a multisync locks to a new mode. Vitrine's own code.

- `MonitorScan`: one band of line rates (a multisync) or two (a dual-scan monitor), a band of field rates, and the
  time to lock again. Profiles:

  | Profile | Line | Field | Source |
  |---|---|---|---|
  | `standard()` | 15-16.5 kHz | 45-65 Hz | a broadcast-standard monitor (estimate) |
  | `c1942()` | 15.6-15.8 and 27-31.5 kHz | 47-75 Hz | the 1940/1942 reference (A4000 guide: 27.3 kHz, taken from 27 so DblPAL's 27.28 shows) |
  | `c1950()` | 15-35 kHz | 50-80 Hz (from 49, for PAL's 49.92) | the 1950 reference (A4000 guide), CRT Database |
  | `c1960()` | 15-38 kHz | 50-87 Hz (from 49) | the 1960 service manual (its 15.75 kHz floor would refuse PAL; others give 15) |
  | `akf18()` | 15-38 kHz | 47-90 Hz | the AKF18's manual |
  | `vga()` | 31-32 kHz | 50-75 Hz | VGA's 31.47 kHz (estimate of the band) |
| `x1_dual()` | 15-16.5 and 24-25.5 kHz | 55-65 Hz | the X1 turbo's 15.72 and 24.96 kHz (bands estimated) |

  The relock times (500 ms a multisync, 800 ms the 1942's relay) are estimates.
- `MultisyncTimebase`: fed the signal's rates once a frame. The first mode after power-on shows at once; a later
  change of more than 1% in either rate is a new mode, blank for the relock time; a mode outside the ranges shows
  nothing. Integer throughout and part of the machine's state.

Used by the Archimedes (its VIDC drawn a frame at a time) and the X1 turbo (over its two `crt_monitor`s, one a scan
rate). See docs/multisync.md.

Tests: `tests/multisync_monitor_tests.cpp`.
