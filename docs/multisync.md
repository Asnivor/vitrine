# Multisync and dual-scan monitors

Backlog item 21. The user, 2026-12-20: multisync next.

## What exists

- `devices/video/crt_monitor`: a CRT fed RGB and composite sync a pixel at a time, with each model's line and field
  timebases (CTM644, Cub, 1702, 1084S, TV). One line rate per profile.
- `devices/video/multisync_monitor` (2026-12-20): a monitor's ranges (`MonitorScan`: the 1942's two bands, the 1950,
  1960 and AKF18 multisyncs, VGA, a standard 15 kHz monitor) and a frame-level timebase (`MultisyncTimebase`): in
  range or not, and blank while it locks to a new mode.

## Done

- **Archimedes** (2026-12-20): a cosmetic Monitor setting (Standard 15 kHz, AKF18 multiscan, VGA; AKF18 by default).
  The VIDC's line and field rates go to the timebase once a frame; a mode the monitor can't take shows black, and a
  mode change blanks for half a second while the multiscan locks. The machine runs the same whatever the monitor.

- **X1 turbo** (2026-12-20): it already kept a `CrtMonitor` for each scan rate (15.72 kHz, 262 lines; 24.96 kHz,
  416 lines) and switched between them without allocating; the timebase now sits over them. A Monitor setting:
  the turbo's dual-scan display (the default; blank for 800 ms while it switches over) or a 15 kHz monitor, which
  shows nothing of the 24 kHz modes.
- **PC-88**: nothing to do. Its 24 kHz monitor is a sync setting fixed at power-on (the DIP switch), so it never
  switches scan rate while running.

## Next

1. **The Amiga**: vAmiga stores BEAMCON0 and HTOTAL but does nothing with them, so it has no productivity (31 kHz),
   scan-doubled or programmable modes. Those need emulating in vAmiga first (Agnus's variable beam counters, the
   DMA slots, Denise's output); then the Amiga's Monitor setting takes the 1942, 1950 and 1960 ranges.
2. **Steady scale**: each mode keeps its own picture at the tube's 4:3, so the presenter fills the same tube in
   every mode; resampling all modes into one raster would make uneven scanlines.
