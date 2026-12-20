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

- **The Amiga** (2026-12-20): ECS's programmable beam, a vAmiga patch (vAmiga stores BEAMCON0 and HTOTAL but did
  nothing with them). With BEAMCON0's VARBEAMEN, HTOTAL + 1 is the line's DMA cycles and VTOTAL + 1 the frame's lines,
  taken at the end of a line: the beam's arithmetic and frame lengths follow them, the end of line (and the sprite DMA
  update) move to the line's last cycle, the second VBL strobe is held inside the line, and the frame buffers hold 628
  lines (VPIXELS was 313). Vitrine draws a programmed frame a row a line, from VBSTOP, one super-hires texel a pixel,
  the line centred (as a multisync's controls would); its refresh rate follows the beam. The Monitor setting gives the
  ranges: the 1942, 1950 and 1960 show it, the 15 kHz monitors nothing (Automatic: the 1942 on the A4000, a 15 kHz
  one elsewhere). Workbench 2.04's Multiscan driver (AddMonitor 3, its Productivity mode $39024) writes BEAMCON0 $1A88,
  HTOTAL $71, VTOTAL $20C, HBSTRT $08, HBSTOP $38, VBSTRT $00, VBSTOP $1D: 31.4 kHz, 59.8 Hz; it boots to the
  AmigaDOS window at 640x480 on an A500 Plus with a 1960. A test boot block programs the same beam.

## Next

1. **The Amiga's other modes**: AGA's scan-doubled ones (DblPAL, DblNTSC, Multiscan through FMODE's BSCAN2 and
   BPLCON3's SCANDBL) and the programmed sync and blanking (HSSTRT/HSSTOP, VARHSYEN, CSCBEN) are not modelled; neither
   is interlace on a programmed frame.
2. **Steady scale**: each mode keeps its own picture at the tube's 4:3, so the presenter fills the same tube in
   every mode; resampling all modes into one raster would make uneven scanlines.
