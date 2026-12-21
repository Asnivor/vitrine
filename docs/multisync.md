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

- **AGA's modes, interlace and the sync** (2026-12-20): Workbench 3.0's own drivers on an A1200 (Kickstart 3.1), each
  booted from a copy of its Workbench disk with the driver in Devs:Monitors and screenmode.prefs choosing the mode:
  - DblPAL HiRes flicker-free ($A9004): BEAMCON0 $1B88, HTOTAL $81 (130 cycles, 27.28 kHz on PAL's clock), VTOTAL
    $23D (574 lines, 47.5 Hz), VBSTOP $16, FMODE's SSCAN2 for the pointer; 640x512 on a 1942. The 1942's upper band
    (27.3-31.5 kHz) is taken from 27 kHz so that its own DblPAL shows; the 1960 (50-87 Hz) does not take 47.5 Hz.
  - Multiscan Productivity ($39024): HTOTAL $79 (122 cycles, 29.07 kHz), VTOTAL $1F9 (506 lines, 57.4 Hz).
  - Productivity Interlace ($39025): the same beam with BPLCON0's LACE; a programmed frame interlaced is drawn two
    rows a line, each field on its own rows (the frame buffer holds 1152 rows).
  With BEAMCON0's VARHSYEN, the picture is centred between the end of horizontal sync (HSSTOP) and the next sync
  (HSSTRT), as the monitor's timebase places it; without, the line is centred. vAmiga already scan-doubles sprites
  and bitplanes (FMODE's SSCAN2 and BSCAN2). The 1942's DblPAL and the interlaced beam have boot-block tests besides.

- **Programmed horizontal blanking** (2026-12-20): HBSTRT/HBSTOP count Denise's horizontal position in super-hires
  (35 ns) steps, bits 0-7 in 280 ns and bits 8-10 the 35 ns ones: the display window's coordinates, not Agnus's DMA
  cycles (Linux's amifb puts HBSTOP 4 after DIWSTRT and HBSTRT 4 after DIWSTOP). Read as DMA cycles, Workbench 2.04's
  values would have blanked a third of its own screen. The blanking applies on AGA only, with BPLCON0's ECSENA and
  BPLCON3's EXTBLKEN (WinUAE's notes: ECS Denise has no HBSTRT/HBSTOP); Workbench 3.0's drivers set both (BPLCON3
  $0C81) and blank Denise's positions 64 to 240, left of what the monitor shows. A boot-block test programs a band in
  the middle of a red screen: black on an A1200, red on an A600. Kickstart 3.1 leaves VBSTRT at 1: a program that
  sets VARVBEN without VBSTRT and VBSTOP blanks its whole frame, as on the hardware.

- **Steady scale** (2026-12-21): each mode keeps its own raster, and the core reports one display size for all of
  them, so the presenter fills the same 4:3 tube in every mode and the picture keeps its place and scale across a mode
  change, integer scaling included (whose multiple follows the display size, not the mode's lines). The Amiga (768 x
  576) and the X1 (720 x 540, both monitors) already did; the Archimedes reported each mode's lines (a 256-line mode
  as 341 x 256, a VGA one as 640 x 480) and now reports 640 x 480 for all (test "Archimedes: every mode fills the same
  tube"). Resampling every mode into one raster instead would make uneven scanlines.

Backlog 21 is done.
