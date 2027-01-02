// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/tv_decoder/tv_decoder.h"

#include "devices/video/tv_decoder/four.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace vitrine::devices {

TvDecoder::TvDecoder() { set_params(Params{}); }

namespace {

constexpr double kPi = 3.14159265358979323846;
// 100/3 degrees: the I axis against V (VICE's)
const float kCos33 = static_cast<float>(std::cos(kPi / 180.0 * 100.0 / 3.0));
const float kSin33 = static_cast<float>(std::sin(kPi / 180.0 * 100.0 / 3.0));

// So many lines of the picture are worked on at once. Their samples lie side by side: all of the first, then all of the
// second. The filter goes from sample to sample and couldn't be hurried within a line.
constexpr std::size_t kLines = 8, kHalf = kLines / 2;

// A Gaussian low-pass in place, by Young and van Vliet's recursive filter (forward and backward third-
// order passes; edges held). A Gaussian's response is exp(-2 pi^2 sigma^2 f^2): -3 dB at
// f = 0.1325 / sigma. Below half a sample of sigma it passes the signal as it is.
void gauss(std::vector<float>& samples, std::size_t n, float sigma, std::vector<float>& tmp) {
  if (sigma < 0.5f || n < 4) {
    return;
  }
  const double q = sigma >= 2.5f ? 0.98711 * sigma - 0.96330 : 3.97156 - 4.14554 * std::sqrt(1.0 - 0.26891 * sigma);
  const double b0 = 1.57825 + 2.44413 * q + 1.4281 * q * q + 0.422205 * q * q * q;
  const double b1 = (2.44413 * q + 2.85619 * q * q + 1.26661 * q * q * q) / b0;
  const double b2 = -(1.4281 * q * q + 1.26661 * q * q * q) / b0;
  const double b3 = (0.422205 * q * q * q) / b0;
  const Four fb = Four::of(static_cast<float>(1.0 - (b1 + b2 + b3)));
  const Four f1 = Four::of(static_cast<float>(b1)), f2 = Four::of(static_cast<float>(b2)),
             f3 = Four::of(static_cast<float>(b3));
  tmp.resize(n * kLines);
  const auto pass = [&](const float* from, float* to, std::ptrdiff_t step) {
    Four a1 = Four::load(from), a2 = a1, a3 = a1;
    Four b1 = Four::load(from + kHalf), b2 = b1, b3 = b1;
    for (std::size_t i = 0; i < n; ++i, from += step, to += step) {
      const Four a = fb * Four::load(from) + f1 * a1 + f2 * a2 + f3 * a3;
      const Four b = fb * Four::load(from + kHalf) + f1 * b1 + f2 * b2 + f3 * b3;
      a.store(to);
      b.store(to + kHalf);
      a3 = a2;
      a2 = a1;
      a1 = a;
      b3 = b2;
      b2 = b1;
      b1 = b;
    }
  };
  constexpr auto kStep = static_cast<std::ptrdiff_t>(kLines);
  pass(samples.data(), tmp.data(), kStep);
  const std::size_t last = (n - 1) * kLines;
  pass(tmp.data() + last, samples.data() + last, -kStep);
}

float sigma_for(double sample_hz, double bandwidth_hz) {
  return bandwidth_hz <= 0 ? 0.0f : static_cast<float>(0.1325 * sample_hz / bandwidth_hz);
}

} // namespace

void TvDecoder::set_params(const Params& params) {
  p_ = params;
  luma_sigma_px_ = sigma_for(p_.pixel_hz, p_.luma_hz);
  chroma_sigma_px_ = sigma_for(p_.pixel_hz, p_.chroma_hz);
  make_gamma_table();
}

void TvDecoder::make_gamma_table() {
  // the CRT's gamma (the signal is the voltage; light is its power) into sRGB's
  const double source = p_.standard == Standard::Pal ? 2.8 : 2.2;
  gamma_.resize(4096);
  for (std::size_t i = 0; i < gamma_.size(); ++i) {
    const double v = static_cast<double>(i) / 4095.0;
    gamma_[i] = static_cast<std::uint8_t>(std::lround(std::clamp(std::pow(std::pow(v, source), 1.0 / 2.2), 0.0, 1.0) * 255.0));
  }
}

void TvDecoder::decode(const float* y, const float* u, const float* v, int width, int height, int in_stride,
                       double phase0, double cycles_per_line, bool first_line_switch, std::uint32_t* out,
                       int out_stride) {
  const auto w = static_cast<std::size_t>(width);
  const bool pal = p_.standard == Standard::Pal;
  const double ratio = static_cast<double>(p_.subcarrier_num) / p_.subcarrier_den;  // cycles a pixel
  constexpr std::size_t kOver = 2;  // composite samples a pixel (the subcarrier at most 0.28 cycles a sample)
  line_y_.resize(w * kLines);
  line_u_.resize(w * kLines);
  line_v_.resize(w * kLines);
  prev_u_.assign(w, 0.0f);
  prev_v_.assign(w, 0.0f);
  const Four half = Four::of(0.5f);
  for (int row = 0; row < height; row += static_cast<int>(kLines)) {
    // the last lines are filled up with the picture's last one
    std::array<std::ptrdiff_t, kLines> lines{};
    for (std::size_t line = 0; line < kLines; ++line) {
      lines[line] = std::min<std::ptrdiff_t>(row + static_cast<std::ptrdiff_t>(line), height - 1);
    }
    const auto gather = [&](const float* from, std::size_t px, std::size_t first) {
      const float* const at = from + px;
      return Four::of(at[lines[first] * in_stride], at[lines[first + 1] * in_stride], at[lines[first + 2] * in_stride],
                      at[lines[first + 3] * in_stride]);
    };
    if (p_.input == Input::LumaChroma) {
      for (std::size_t px = 0; px < w; ++px) {
        for (std::size_t part = 0; part < kLines; part += kHalf) {
          gather(y, px, part).store(&line_y_[px * kLines + part]);
          gather(u, px, part).store(&line_u_[px * kLines + part]);
          gather(v, px, part).store(&line_v_[px * kLines + part]);
        }
      }
      gauss(line_y_, w, luma_sigma_px_, tmp_);
      gauss(line_u_, w, chroma_sigma_px_, tmp_);
      gauss(line_v_, w, chroma_sigma_px_, tmp_);
    } else {
      // the composite signal: the machine's pixels held for their time, luma plus chroma on the
      // subcarrier (PAL's V switched each line)
      const std::size_t n = w * kOver;
      comp_.resize(n * kLines);
      du_.resize(n * kLines);
      dv_.resize(n * kLines);
      hp_.resize(n * kLines);
      // the subcarrier repeats every subcarrier_den pixels: one period's sines and cosines
      const std::size_t period = static_cast<std::size_t>(p_.subcarrier_den) * kOver;
      sin_.resize(period * kLines);
      cos_.resize(period * kLines);
      std::array<float, kLines> switched{};
      for (std::size_t line = 0; line < kLines; ++line) {
        const double line_phase = phase0 + cycles_per_line * static_cast<double>(lines[line]);
        switched[line] = pal && ((lines[line] & 1) != 0) != first_line_switch ? -1.0f : 1.0f;
        for (std::size_t k = 0; k < period; ++k) {
          const double ph = 2.0 * kPi * (line_phase + ratio * (static_cast<double>(k) + 0.5) / static_cast<double>(kOver));
          sin_[k * kLines + line] = static_cast<float>(std::sin(ph));
          cos_[k * kLines + line] = static_cast<float>(std::cos(ph));
        }
      }
      const std::array<Four, 2> vs{Four::load(switched.data()), Four::load(switched.data() + kHalf)};
      const Four two = Four::of(2.0f);
      const auto each = [&](auto&& work) { // with the place in the arrays, that in the period, and which half
        for (std::size_t k = 0, wave = 0; k < n; ++k, wave = wave + 1 == period ? 0 : wave + 1) {
          for (std::size_t part = 0; part < 2; ++part) {
            work(k * kLines + part * kHalf, wave * kLines + part * kHalf, part);
          }
        }
      };
      each([&](std::size_t at, std::size_t wave, std::size_t part) {
        const std::size_t px = at / (kLines * kOver), first = part * kHalf;
        const Four sample = gather(y, px, first) + gather(u, px, first) * Four::load(&sin_[wave]) +
                            vs[part] * gather(v, px, first) * Four::load(&cos_[wave]);
        sample.store(&comp_[at]);
        sample.store(&hp_[at]);
      });
      // the chroma band-pass before the demodulator: the signal less its low frequencies (a Gaussian of two
      // pixels passes about 98% at the subcarrier; the luma's DC and low detail go)
      gauss(hp_, n, p_.chroma_band_pixels * kOver, tmp_);
      each([&](std::size_t at, std::size_t wave, std::size_t part) {
        const Four band = Four::load(&comp_[at]) - Four::load(&hp_[at]);
        // synchronous demodulation
        (two * band * Four::load(&sin_[wave])).store(&du_[at]);
        (two * vs[part] * band * Four::load(&cos_[wave])).store(&dv_[at]);
      });
      const float cs = chroma_sigma_px_ * kOver;
      gauss(du_, n, cs, tmp_);
      gauss(dv_, n, cs, tmp_);
      // the luma: the signal less the chroma found in it (the trap), then the luma path's bandwidth
      each([&](std::size_t at, std::size_t wave, std::size_t part) {
        const Four chroma = Four::load(&du_[at]) * Four::load(&sin_[wave]) +
                            vs[part] * Four::load(&dv_[at]) * Four::load(&cos_[wave]);
        (Four::load(&comp_[at]) - chroma).store(&comp_[at]);
      });
      gauss(comp_, n, luma_sigma_px_ * kOver, tmp_);
      const auto to_pixels = [&](const std::vector<float>& from, std::vector<float>& to) {
        for (std::size_t px = 0; px < w; ++px) {
          for (std::size_t part = 0; part < kLines; part += kHalf) {
            const float* const at = &from[px * kOver * kLines + part];
            ((Four::load(at) + Four::load(at + kLines)) * half).store(&to[px * kLines + part]);
          }
        }
      };
      to_pixels(comp_, line_y_);
      to_pixels(du_, line_u_);
      to_pixels(dv_, line_v_);
    }
    // aperture compensation: the luma against its own blur
    if (p_.aperture > 0.0f) {
      std::vector<float>& blur = du_;
      blur.assign(line_y_.begin(), line_y_.end());
      gauss(blur, w, 0.9f, tmp_);
      const Four aperture = Four::of(p_.aperture);
      for (std::size_t at = 0; at < w * kLines; at += kHalf) {
        const Four luma = Four::load(&line_y_[at]);
        (luma + aperture * (luma - Four::load(&blur[at]))).store(&line_y_[at]);
      }
    }
    // PAL's delay line: this line's chroma averaged with the last's
    if (pal && p_.delay_line) {
      const auto delay = [&](std::vector<float>& chroma, std::vector<float>& before) {
        for (std::size_t px = 0; px < w; ++px) {
          float* const at = &chroma[px * kLines];
          const Four first = Four::load(at), second = Four::load(at + kHalf);
          const Four first_moved = first.rotated(), second_moved = second.rotated();
          const Four last = Four::of(row > 0 ? before[px] : at[0]); // the picture's first line stays as it is
          before[px] = at[kLines - 1];
          (half * (first + first_moved.with_first_of(last))).store(at);
          (half * (second + second_moved.with_first_of(first_moved))).store(at + kHalf);
        }
      };
      delay(line_u_, prev_u_);
      delay(line_v_, prev_v_);
    }
    show(out, out_stride, width, row, std::min(height - row, static_cast<int>(kLines)));
  }
}

// To RGB, the picture controls and the gamma: the lines worked on, of which `count` from `row` on are the picture's.
void TvDecoder::show(std::uint32_t* out, int out_stride, int width, int row, int count) const {
  const bool pal = p_.standard == Standard::Pal;
  const double tint = p_.tint_degrees * kPi / 180.0;
  const Four ct = Four::of(static_cast<float>(std::cos(tint))), st = Four::of(static_cast<float>(std::sin(tint)));
  const Four sat = Four::of(p_.saturation * p_.chroma_scale);
  const Four brightness = Four::of(p_.brightness), contrast = Four::of(p_.contrast);
  const Four most = Four::of(4095.0f), half = Four::of(0.5f);
  std::array<std::array<std::int32_t, kLines>, 3> levels{};
  for (std::size_t px = 0; px < static_cast<std::size_t>(width); ++px) {
    for (std::size_t part = 0; part < kLines; part += kHalf) {
      const std::size_t at = px * kLines + part;
      const Four line_u = Four::load(&line_u_[at]), line_v = Four::load(&line_v_[at]);
      const Four yy = (Four::load(&line_y_[at]) + brightness) * contrast;
      const Four uu = (line_u * ct - line_v * st) * sat;
      const Four vv = (line_u * st + line_v * ct) * sat;
      std::array<Four, 3> rgb{};
      if (p_.green) {
        rgb = {Four::of(0.0f), yy, Four::of(0.0f)};
      } else if (pal) {
        // YUV to CbCr, the JPEG matrix (VICE's PAL decoder)
        const Four cb = uu / Four::of(0.493111f), cr = vv / Four::of(0.877283f);
        rgb = {yy + Four::of(1.402f) * cr, yy - Four::of(0.344136f) * cb - Four::of(0.714136f) * cr,
               yy + Four::of(1.772f) * cb};
      } else {
        // NTSC: demodulated on the I and Q axes (33 degrees round from U and V), and a consumer
        // decoder's matrix (the SONY one VICE uses)
        const Four ii = vv * Four::of(kCos33) - uu * Four::of(kSin33);
        const Four qq = uu * Four::of(kCos33) + vv * Four::of(kSin33);
        rgb = {yy + Four::of(1.630f) * ii + Four::of(0.317f) * qq, yy - Four::of(0.378f) * ii - Four::of(0.466f) * qq,
               yy - Four::of(1.089f) * ii + Four::of(1.677f) * qq};
      }
      for (std::size_t colour = 0; colour < 3; ++colour) {
        (rgb[colour].limited() * most + half).store_whole(&levels[colour][part]);
      }
    }
    std::uint32_t* to = out + static_cast<std::ptrdiff_t>(row) * out_stride + px;
    for (std::size_t line = 0; line < static_cast<std::size_t>(count); ++line, to += out_stride) {
      const auto level = [&](std::size_t colour) {
        return static_cast<std::uint32_t>(gamma_[static_cast<std::size_t>(levels[colour][line])]);
      };
      *to = 0xFF000000u | level(0) << 16 | level(1) << 8 | level(2);
    }
  }
}

} // namespace vitrine::devices
