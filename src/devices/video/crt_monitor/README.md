# CRT monitor

A CRT monitor fed RGB (or luminance) and composite sync a pixel at a time: its beam, its horizontal
phase-locked loop, its triggered vertical oscillator, a light gun's sensor, and the picture controls
(brightness, contrast, V-Hold, frame blending). Everything that belongs to one model of monitor is a
`Profile`: the Amstrad CTM644, the Microvitec Cub, and Commodore's 1702 and 1084S. The monitor is in `crt_monitor.{h,cpp}`; tests are in
`tests/`.

## Where it comes from

- **Ported from CPCHawk's `Screen.cs` (CRTScreen)**, the user's own work in AIHawk, so it carries
  Vitrine's plain GPL header. The CTM644's constants come from its service manual (the LA7800 sync IC)
  and were fitted to Shaker's photographs of real hardware.
- **Facts from** "The Amstrad CPC CRTC Compendium" v1.11 (ACCC n.n; no text reproduced).
- **Tests:** `tests/crt_monitor_tests.cpp`, ported from CPCHawk's CpcScreenTests.

## The Microvitec Cub (`Profile::cub()`, for the BBC Micro)

From the Cub's service manual (Microvitec Series 3 colour displays, the 1431/1432; kept local in
`tests/data/local/bbc/ref/cub`).

**The line timebase is a TDA1180P.** Its 7 µs coincidence gate decides how it locks:
- **Locked**, the phase detector takes only pulses inside the gate, with a long time constant, and
  other pulses in the line pull nothing: none of the CTM644's second-sync pull.
- **Out of coincidence**, the short time constant swings the oscillator half the error a line.
- **During field sync** the line phase detector is inhibited.
- **The line pull-in** is 15-16 kHz.

**The field timebase is a TDA1170S,** with a pull-in of 45-65 Hz.

**The line flyback** takes 11.8 µs.

**Interlaced rows** (`interlace_rows`): rows follow the scanlines counted since the field sync ended.
The field timebase triggers on the pulse's leading edge, so a field whose pulse begins half a line later
draws every line half a line earlier on its ramp: a row higher.
- The field is told by the pulse's length. A 6845's mid-line pulse still ends at a line start (it is
  counted in whole lines), so it is half a line shorter. Whole lines mean the lower field, and about half
  a line over means the upper one, with a quarter line's margin either way.
- The line phase where the pulse ends can't tell them, because the two fields end alike. Deciding by it
  drew both of mode 7's fields on the same rows, doubled. Each field holds half of every character, so
  the blended picture blurred and jumped by half a line as frames were dropped or repeated.
- An interlaced signal draws each field on its own rows, the two interleaved as on the tube.
- A progressive one fills both rows of each scanline.
- The CTM644's profile keeps the old time-based rows.

## Commodore's monitors (`Profile::c1702()`, `c1084s()`, `tv()`, for the C64)

Fed the VIC-II's own composite sync (from VIC-II Kawari's re-creation of the chips' output: the line sync,
three lines of equalising pulses, three of broad pulses, three more of equalising pulses), at the VIC's dot
clock. A `Signal` gives the clock, the line and field and the sync's width; the profile is built from it
(`line_pixels` and `pixel_hz` put the line off the CPC's whole-microsecond grid).

**Where the picture lies.** Each monitor's scan is the broadcast standard's active picture (PAL: 52 us of
the line and 288 lines; NTSC: 52.6 us and 243) less the tube's overscan: about 6% for the 1702 (a TV's), 3%
for the 1084S (a computer monitor, set up for 80 columns), 8% for a TV. Its centring controls (the 1702's
H.POSITION, the 1084S's H. centring) are set up for the C64: they centre the VIC's own picture (`Signal`'s
active area), which a standard-centred scan would show 1.8 us left of centre on NTSC. So the overscan cuts the
edges of the C64's border: about 10 pixels a side on a PAL 1702, 3 on a 1084S. The overscans are estimates.

**The line oscillator's own frequency** (`h_free_run_centihz` and the rest; `set_h_hold`). It runs free at its
own rate, and locks to a signal within its holding range, catching one again within its catching range. Locked,
the loop's finite gain leaves a static phase error: the frequency difference over the control sensitivity,
moving the picture across. Out of lock, the pulses steer nothing, and the picture tears into slanting bands.
- **1701/1702** (service manual 314004-001: an HA11244 line and field oscillator, H-Hold and V-Hold on the
  front). The manual gives no ranges, so a typical AFC's are used: it holds within 800 Hz and catches within
  500, at 2.5 kHz/us. The H-Hold knob moves it 50 Hz a step. The field is triggered (V-Hold), free-running at
  55 Hz NTSC (46 Hz PAL) and pulling in 10 Hz (16.5 Hz) above.
- **1084S-P** (service manual 314688-01: a TDA2579A; its data sheet). It holds within 800 Hz and catches
  within 1100, at 5 kHz/us (the normal time constant). A coincidence gate takes only pulses near the expected
  one, and the phase detector is inhibited through the field sync.

**The 1084S's counting divider** (`v_divider`). It counts two a line from its reset, and takes a field sync only
inside a window:
- the search window first (488-722 half lines);
- after 12 syncs approved, the narrow window of the standard the count fell in (522-528, or 622-628; a C64's
  312 lines are 624, its 263 are 526);
- with no sync in the window, it resets itself at the window's end. In the narrow window each miss counts down,
  and at none left it searches again.

The reset comes half a line after the sync began. Switched on mid-field, it takes five fields of 361.5-line
resets to walk the C64's sync into its window.

Neither the line oscillator's frequency nor the divider is in the state: both come from the settings, or settle
within a few fields. Only the C64 uses them, and it keeps its monitor out of the state (its picture is display
only).

## Savestates

The visible picture is part of the state (RGB, the picture area). It is the frame the next one is
blended with, and, interlaced, the other field's rows still showing. Without it the first picture after
a load differed from the original run's.
