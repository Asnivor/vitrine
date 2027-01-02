<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# TV decoder

A colour monitor's or TV's decoding of a machine's luma and chroma: what the screen makes of the signal,
for monitors fed luma and chroma or composite rather than RGB. It was written for the C64's monitors (the
1701/1702, 1084S, a TV over RF; docs/research/commodore-monitors.md), and the Spectrum's and CPC's TVs over
RF can use it too. It is cosmetic: it makes the picture shown and recorded, never the machine's state.

**Written for Vitrine.** The colour matrices are VICE's (`vice/src/video/video-color.c`, GPL-2.0-or-later):
- PAL: YUV to CbCr, then the JPEG matrix;
- NTSC: the I and Q axes 33° round, then the SONY matrix;
- the chroma scaled by 1/1.75.

`vic2_palette`'s clean decode uses the same matrices, so a flat field decodes alike in both.

## The model

- **Luma and chroma** (S-video):
  - the luma low-passed to the monitor's bandwidth (5 MHz or so: barely softer than the pixels);
  - the chroma to its own (about 1 MHz: colour edges smear over a few pixels).
- **Composite:**
  - **The signal:** the pixels held for their time, luma plus chroma on the subcarrier, sampled twice a
    pixel. The subcarrier is an exact fraction of the pixel clock (the VIC-II's: 7/16 NTSC, 9/16 PAL).
    It repeats every 16 pixels, so one period is tabulated per line.
  - **The chroma:** band-passed (the signal less a two-pixel low-pass), synchronously demodulated and
    low-passed.
  - **The luma:** the signal less the chroma so found (an ideal chroma trap), then low-passed.
  - What comes out of that rather than being faked: luma detail near the subcarrier decodes as false
    colour (cross-colour), and chroma left in the luma shows as dot crawl.
- **PAL:**
  - V switches sign each line;
  - the delay line averages each line's chroma with the line before. A source whose alternate lines carry
    different hue errors (the VIC-II's, measured) comes out with their average; with the delay line off,
    Hanover bars.
- **Aperture compensation** (the 1702's edge peaking): the luma plus a share of itself less its own blur.
- **The gamma:** the CRT's (2.8 PAL, 2.2 NTSC) to sRGB's 2.2, by table.

The low-passes are Gaussians, done with Young and van Vliet's recursive filter (forward and backward,
third order). A Gaussian is 3 dB down at 0.1325 / sigma.

**Cost.** The filters work on eight lines at once (`four.h`: SSE, or the compiler's vectors on other machines), which gives the
same picture to the bit as a line at a time, in about a quarter of the time.

## RGB machines

`rgb_television.*` is the decoder for a machine that makes red, green and blue and has an encoder to composite behind
them: it takes the finished picture, and how much of the colour carrier's cycle goes into a dot. Every picture starts
with the carrier alike. The Master System's and the Mega Drive's carrier and dots come from one crystal, with whole cycles in a line, so
that is right for them; the Camputers Lynx's carrier is its own and would crawl slowly.

## Tests

`tests/tv_decoder_tests.cpp`:
- a grey stays grey, and white is white, on both inputs;
- a colour edge smears while a luma edge stays sharp;
- composite decodes a flat colour as luma and chroma do;
- PAL's delay line evens out alternating hue errors (and without it, they stay);
- an RGB picture's flat colours keep their colours, and every other column dark blends with its neighbours where the
  pattern is near the carrier (320 dots a line in NTSC).
