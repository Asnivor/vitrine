# multisync_monitor

A monitor's scanning ranges and its timebase a frame at a time: whether a signal's line and field rates are
within what the monitor takes, and the blank while a multisync locks to a new mode. Vitrine's own code.

- `MonitorScan`: one band of line rates (a multisync) or two (a dual-scan monitor), a band of field rates, and the
  time to lock again. Profiles:

  | Profile | Line | Field | Source |
  |---|---|---|---|
  | `standard()` | 15-16.5 kHz | 45-65 Hz | a broadcast-standard monitor (estimate) |
  | `c1942()` | 15.6-15.8 and 27.3-31.5 kHz | 47-75 Hz | the 1940/1942 reference (A4000 guide) |
  | `c1950()` | 15-35 kHz | 50-80 Hz | the 1950 reference (A4000 guide), CRT Database |
  | `c1960()` | 15-38 kHz | 50-87 Hz | the 1960 service manual (its 15.75 kHz floor would refuse PAL; others give 15) |
  | `akf18()` | 15-38 kHz | 47-90 Hz | the AKF18's manual |
  | `vga()` | 31-32 kHz | 50-75 Hz | VGA's 31.47 kHz (estimate of the band) |

  The relock times (500 ms a multisync, 800 ms the 1942's relay) are estimates.
- `MultisyncTimebase`: fed the signal's rates once a frame. The first mode after power-on shows at once; a later
  change of more than 1% in either rate is a new mode, blank for the relock time; a mode outside the ranges shows
  nothing. Integer throughout and part of the machine's state.

For a machine drawn a frame at a time (the Archimedes' VIDC). A machine feeding `crt_monitor` a pixel at a time has
a beam of its own; a multisync built on that is the next step (docs/multisync.md).

Tests: `tests/multisync_monitor_tests.cpp`.
