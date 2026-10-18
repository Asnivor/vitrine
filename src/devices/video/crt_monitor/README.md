# CRT monitor

A CRT monitor fed RGB (or luminance) and composite sync a pixel at a time: its beam, its horizontal
phase-locked loop, its triggered vertical oscillator, a light gun's sensor, and the picture controls
(brightness, contrast, V-Hold, frame blending). Everything that belongs to one model of monitor is a
`Profile`; the Amstrad CTM644 is the first. The monitor is in `crt_monitor.{h,cpp}`; tests are in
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

## Savestates

The visible picture is part of the state (RGB, the picture area). It is the frame the next one is
blended with, and, interlaced, the other field's rows still showing. Without it the first picture after
a load differed from the original run's.
