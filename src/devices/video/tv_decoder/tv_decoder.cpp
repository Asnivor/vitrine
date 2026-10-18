// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/tv_decoder/tv_decoder.h"

#include <algorithm>
#include <cmath>

namespace vitrine::devices {

TvDecoder::TvDecoder() { set_params(Params{}); }


namespace {

constexpr double kPi = 3.14159265358979323846;
// 100/3 degrees: the I axis against V (VICE's)
const float kCos33 = static_cast<float>(std::cos(kPi / 180.0 * 100.0 / 3.0));
const float kSin33 = static_cast<float>(std::sin(kPi / 180.0 * 100.0 / 3.0));

// A Gaussian low-pass in place, by Young and van Vliet's recursive filter (forward and backward third-
// order passes; edges held). A Gaussian's response is exp(-2 pi^2 sigma^2 f^2): -3 dB at
// f = 0.1325 / sigma. Below half a sample of sigma it passes the signal as it is.
void gauss(float* x, int n, float sigma, std::vector<float>& tmp) {
  if (sigma < 0.5f || n < 4) {
    return;
  }
  const double q = sigma >= 2.5f ? 0.98711 * sigma - 0.96330 : 3.97156 - 4.14554 * std::sqrt(1.0 - 0.26891 * sigma);
  const double b0 = 1.57825 + 2.44413 * q + 1.4281 * q * q + 0.422205 * q * q * q;
  const double b1 = (2.44413 * q + 2.85619 * q * q + 1.26661 * q * q * q) / b0;
  const double b2 = -(1.4281 * q * q + 1.26661 * q * q * q) / b0;
  const double b3 = (0.422205 * q * q * q) / b0;
  const auto fb = static_cast<float>(1.0 - (b1 + b2 + b3));
  const auto f1 = static_cast<float>(b1), f2 = static_cast<float>(b2), f3 = static_cast<float>(b3);
  tmp.resize(static_cast<std::size_t>(n));
  float w1 = x[0], w2 = x[0], w3 = x[0];
  for (int i = 0; i < n; ++i) {
    const float w = fb * x[i] + f1 * w1 + f2 * w2 + f3 * w3;
    tmp[static_cast<std::size_t>(i)] = w;
    w3 = w2;
    w2 = w1;
    w1 = w;
  }
  float y1 = tmp[static_cast<std::size_t>(n - 1)], y2 = y1, y3 = y1;
  for (int i = n - 1; i >= 0; --i) {
    const float y = fb * tmp[static_cast<std::size_t>(i)] + f1 * y1 + f2 * y2 + f3 * y3;
    x[i] = y;
    y3 = y2;
    y2 = y1;
    y1 = y;
  }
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
  line_y_.resize(w);
  line_u_.resize(w);
  line_v_.resize(w);
  prev_u_.assign(w, 0.0f);
  prev_v_.assign(w, 0.0f);
  const bool pal = p_.standard == Standard::Pal;
  const double ratio = static_cast<double>(p_.subcarrier_num) / p_.subcarrier_den;  // cycles a pixel
  const double tint = p_.tint_degrees * kPi / 180.0;
  const float ct = static_cast<float>(std::cos(tint)), st = static_cast<float>(std::sin(tint));
  constexpr int kOver = 2;  // composite samples a pixel (the subcarrier at most 0.28 cycles a sample)
  for (int row = 0; row < height; ++row) {
    const float* yr = y + static_cast<std::ptrdiff_t>(row) * in_stride;
    const float* ur = u + static_cast<std::ptrdiff_t>(row) * in_stride;
    const float* vr = v + static_cast<std::ptrdiff_t>(row) * in_stride;
    const bool vswitch = pal && ((row & 1) != 0) != first_line_switch;
    if (p_.input == Input::LumaChroma) {
      std::copy(yr, yr + width, line_y_.begin());
      std::copy(ur, ur + width, line_u_.begin());
      std::copy(vr, vr + width, line_v_.begin());
      gauss(line_y_.data(), width, luma_sigma_px_, tmp_);
      gauss(line_u_.data(), width, chroma_sigma_px_, tmp_);
      gauss(line_v_.data(), width, chroma_sigma_px_, tmp_);
    } else {
      // the composite signal: the machine's pixels held for their time, luma plus chroma on the
      // subcarrier (PAL's V switched each line)
      const std::size_t n = w * kOver;
      comp_.resize(n);
      du_.resize(n);
      dv_.resize(n);
      const double line_phase = phase0 + cycles_per_line * row;
      const float vs = vswitch ? -1.0f : 1.0f;
      // the subcarrier repeats every subcarrier_den pixels: one period's sines and cosines
      const auto period = static_cast<std::size_t>(p_.subcarrier_den * kOver);
      sin_.resize(period);
      cos_.resize(period);
      for (std::size_t k = 0; k < period; ++k) {
        const double ph = 2.0 * kPi * (line_phase + ratio * (static_cast<double>(k) + 0.5) / kOver);
        sin_[k] = static_cast<float>(std::sin(ph));
        cos_[k] = static_cast<float>(std::cos(ph));
      }
      for (std::size_t k = 0; k < n; ++k) {
        const std::size_t px = k / kOver;
        const float s = sin_[k % period], c = cos_[k % period];
        comp_[k] = yr[px] + ur[px] * s + vs * vr[px] * c;
      }
      // the chroma band-pass before the demodulator: the signal less its low frequencies (a Gaussian of two
      // pixels passes about 98% at the subcarrier; the luma's DC and low detail go)
      hp_.assign(comp_.begin(), comp_.end());
      gauss(hp_.data(), static_cast<int>(n), 2.0f * kOver, tmp_);
      for (std::size_t k = 0; k < n; ++k) {
        const float band = comp_[k] - hp_[k];
        // synchronous demodulation
        du_[k] = 2.0f * band * sin_[k % period];
        dv_[k] = 2.0f * vs * band * cos_[k % period];
      }
      const float cs = chroma_sigma_px_ * kOver;
      gauss(du_.data(), static_cast<int>(n), cs, tmp_);
      gauss(dv_.data(), static_cast<int>(n), cs, tmp_);
      // the luma: the signal less the chroma found in it (the trap), then the luma path's bandwidth
      for (std::size_t k = 0; k < n; ++k) {
        comp_[k] -= du_[k] * sin_[k % period] + vs * dv_[k] * cos_[k % period];
      }
      gauss(comp_.data(), static_cast<int>(n), luma_sigma_px_ * kOver, tmp_);
      for (std::size_t px = 0; px < w; ++px) {
        float ys = 0, us = 0, vv = 0;
        for (int j = 0; j < kOver; ++j) {
          ys += comp_[px * kOver + j];
          us += du_[px * kOver + j];
          vv += dv_[px * kOver + j];
        }
        line_y_[px] = ys / kOver;
        line_u_[px] = us / kOver;
        line_v_[px] = vv / kOver;
      }
    }
    // aperture compensation: the luma against its own blur
    if (p_.aperture > 0.0f) {
      std::vector<float>& blur = du_;
      blur.assign(line_y_.begin(), line_y_.end());
      gauss(blur.data(), width, 0.9f, tmp_);
      for (std::size_t i = 0; i < w; ++i) {
        line_y_[i] += p_.aperture * (line_y_[i] - blur[i]);
      }
    }
    // PAL's delay line: this line's chroma averaged with the last's
    if (pal && p_.delay_line) {
      for (std::size_t i = 0; i < w; ++i) {
        const float cu = line_u_[i], cv = line_v_[i];
        if (row > 0) {
          line_u_[i] = 0.5f * (cu + prev_u_[i]);
          line_v_[i] = 0.5f * (cv + prev_v_[i]);
        }
        prev_u_[i] = cu;
        prev_v_[i] = cv;
      }
    }
    // to RGB (VICE's decoder: YUV to CbCr, the JPEG matrix), the picture controls and the gamma
    std::uint32_t* o = out + static_cast<std::ptrdiff_t>(row) * out_stride;
    const float sat = p_.saturation * p_.chroma_scale;
    for (std::size_t i = 0; i < w; ++i) {
      const float yy = (line_y_[i] + p_.brightness) * p_.contrast;
      const float uu = (line_u_[i] * ct - line_v_[i] * st) * sat;
      const float vv = (line_u_[i] * st + line_v_[i] * ct) * sat;
      float rgb[3];
      if (p_.green) {
        rgb[0] = 0.0f;
        rgb[1] = yy;
        rgb[2] = 0.0f;
      } else if (pal) {
        // YUV to CbCr, the JPEG matrix (VICE's PAL decoder)
        const float cb = uu / 0.493111f, cr = vv / 0.877283f;
        rgb[0] = yy + 1.402f * cr;
        rgb[1] = yy - 0.344136f * cb - 0.714136f * cr;
        rgb[2] = yy + 1.772f * cb;
      } else {
        // NTSC: demodulated on the I and Q axes (33 degrees round from U and V), and a consumer
        // decoder's matrix (the SONY one VICE uses)
        const float ii = vv * kCos33 - uu * kSin33;
        const float qq = uu * kCos33 + vv * kSin33;
        rgb[0] = yy + 1.630f * ii + 0.317f * qq;
        rgb[1] = yy - 0.378f * ii - 0.466f * qq;
        rgb[2] = yy - 1.089f * ii + 1.677f * qq;
      }
      std::uint32_t px = 0xFF000000u;
      for (int c = 0; c < 3; ++c) {
        const int idx = static_cast<int>(std::clamp(rgb[c], 0.0f, 1.0f) * 4095.0f + 0.5f);
        px |= static_cast<std::uint32_t>(gamma_[static_cast<std::size_t>(idx)]) << (16 - 8 * c);
      }
      o[i] = px;
    }
  }
}

} // namespace vitrine::devices
