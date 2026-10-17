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
