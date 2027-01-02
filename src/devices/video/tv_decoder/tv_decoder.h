// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <vector>

namespace vitrine::devices {

// A colour monitor's or TV's decoder, fed a machine's video as luma and chroma, a pixel at a time: what the
// screen makes of the signal (docs/research/commodore-monitors.md).
// - Separated luma and chroma (S-video: the C64's own cable to the 1702's rear): the luma near full
//   bandwidth, the chroma limited to about a megahertz (colour smears across a few pixels).
// - Composite (the 1702's front jack, a TV): luma and chroma are added on the subcarrier, as the machine's
//   modulator does, at two samples a pixel, and taken apart again: the chroma by synchronous
//   demodulation and a low-pass, the luma by subtracting the chroma so found (the chroma trap). Luma
//   detail near the subcarrier comes out as false colour (cross-colour), and chroma left in the luma
//   crawls over fine patterns (dot crawl), as on the screen.
// - PAL: the V axis switches sign each line, and the delay line averages each line's chroma with the
//   line before (the hue errors of alternate lines cancel; colours blend vertically). NTSC: the tint.
// - Aperture compensation (the 1702's edge peaking): the luma sharpened against its own blur.
// The output is sRGB, the CRT's gamma (2.8 PAL, 2.2 NTSC) taken to sRGB's 2.2.
//
// Cosmetic: it makes the picture shown and recorded, never the machine's state. Floating point is used
// freely (the picture may differ in its last bit between compilers; no state depends on it).
class TvDecoder {
public:
  enum class Standard : std::uint8_t { Pal, Ntsc };
  enum class Input : std::uint8_t { LumaChroma, Composite };

  struct Params {
    Standard standard = Standard::Ntsc;
    Input input = Input::LumaChroma;
    // the subcarrier against the pixel clock, as a fraction (the VIC-II: NTSC 7/16, PAL 9/16)
    int subcarrier_num = 7, subcarrier_den = 16;
    double pixel_hz = 8'181'816.0;
    double luma_hz = 5'000'000.0;    // the luma path's bandwidth (-3 dB)
    double chroma_hz = 1'000'000.0;  // the chroma's
    float chroma_band_pixels = 2.0f; // the Gaussian that parts the chroma from what is below it
    bool delay_line = true;          // PAL: average each line's chroma with the line before
    float aperture = 0.0f;           // edge peaking: 0 none, ~0.3 the 1702's
    float brightness = 0.0f, contrast = 1.0f, saturation = 1.0f, tint_degrees = 0.0f;
    // the chroma's scale against VICE's internal decoder (the measured saturations are divided by
    // 1.75 there; vic2_rgb_palette does the same)
    float chroma_scale = 1.0f / 1.75f;
    // a monochrome picture on the colour tube's green phosphor alone (the 1084S's GREEN switch): the
    // luma drives the green gun, the red and blue are off
    bool green = false;
  };

  // What B-Y and R-Y are multiplied by to be the u and v of decode(), where chroma_scale is 1: a flat colour then comes
  // out as it went in. NTSC's matrix takes U and V, PAL's wants them over the largest that each can be.
  struct Differences {
    float u, v;
  };
  [[nodiscard]] static constexpr Differences differences(Standard standard) {
    return standard == Standard::Pal ? Differences{0.493111f / 1.772f, 0.877283f / 1.402f}
                                     : Differences{0.493111f, 0.877283f};
  }

  TvDecoder();  // (out of line: a default argument of Params{} here is ill-formed while the class is incomplete)
  explicit TvDecoder(const Params& params) { set_params(params); }
  void set_params(const Params& params);
  [[nodiscard]] const Params& params() const { return p_; }

  // One frame of `width` x `height` pixels: each pixel's luma (0 black, 1 white) and chroma (u, v: the
  // amplitude and angle as the chip makes them, against the burst; for PAL already with the line's own
  // V sign undone, i.e. as if every line were a "U + V" line). `phase0` is the subcarrier's phase at the
  // frame's first pixel, in cycles; `cycles_per_line` how much it moves a line; `first_line_switch` the
  // PAL switch on the first line. Writes 0xAARRGGBB to `out` (stride in pixels).
  void decode(const float* y, const float* u, const float* v, int width, int height, int in_stride, double phase0,
              double cycles_per_line, bool first_line_switch, std::uint32_t* out, int out_stride);

private:
  void make_gamma_table();
  void show(std::uint32_t* out, int out_stride, int width, int row, int count) const;

  Params p_;
  float luma_sigma_px_ = 0, chroma_sigma_px_ = 0;
  std::vector<float> line_y_, line_u_, line_v_, prev_u_, prev_v_, comp_, du_, dv_, tmp_, sin_, cos_, hp_;
  std::vector<std::uint8_t> gamma_;  // linearised 12-bit value -> sRGB byte
};

} // namespace vitrine::devices
