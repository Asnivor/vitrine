# 6845 CRTC

The cathode ray tube controller in the five variants the Amstrad CPC range shipped with (the CPC
community's type numbers 0-4, and 1-B), usable by any machine built round a 6845 (the BBC Micro's is a
type 0 or 2 part). The chip is in `crtc6845.h` and `crtc6845.inl`, a template on its `Listener` (the
machine, told of the sync edges). Tests are in `tests/`.

## Where it comes from

- **Ported from CPCHawk's CRTC** (`CRTC.cs`, `CRTC.Engine.cs` and `CRTC.Type0`-`Type4`), the user's own
  work in AIHawk, so it carries Vitrine's plain GPL header. One frame engine runs every type; what
  differs is a set of traits chosen when the chip is made, and a few hooks that switch on the type. There
  are no virtual calls: `clock()` runs once a microsecond.
- **The behaviour** follows "The Amstrad CPC CRTC Compendium" v1.11 by Longshot / Logon System (CC
  BY-NC-ND), cited by section (ACCC n.n). Only facts are taken from it; none of its text is reproduced.
  It was checked against Shaker's photographs of real chips in AIHawk.
- **Tests:** `crtc6845_tests.cpp` and `crtc6845_counting_tests.cpp`, ported from CPCHawk's CpcCrtcTests
  and CpcCrtcCountingTests. The Shaker suites themselves are not ported (docs/amstradcpc.md §6).

## The cursor (added for the BBC Micro)

The CPC leaves CUDISP unconnected; the BBC's Video ULA draws it. `update_cursor()` raises CUDISP when:
- the video pointer is on R14:R15;
- the raster is within R10-R11;
- the display is on;
- the blink allows it (R10 bits 5-6: steady, off, or a 16- or 32-field cycle, counted on VSYNC).

R8 bits 6-7 delay it by 0-2 characters, or turn it off (3), on the parts with the skew functions.
`ra()` gives the raster address presented with the video pointer, for a machine (the BBC) that forms
its own fetch address.
