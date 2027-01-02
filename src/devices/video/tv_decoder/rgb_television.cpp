// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/tv_decoder/rgb_television.h"

#include <cstddef>

namespace vitrine::devices {

namespace {

constexpr double kNtscCarrier = 3'579'545.0;
constexpr double kPalCarrier = 4'433'618.75;

TvDecoder::Params settings(const RgbTelevision::Signal& signal) {
  const double dots_per_cycle = static_cast<double>(signal.dots) / signal.carrier;
  TvDecoder::Params params;
  params.standard = signal.pal ? TvDecoder::Standard::Pal : TvDecoder::Standard::Ntsc;
  params.input = TvDecoder::Input::Composite;
  params.subcarrier_num = signal.carrier;
  params.subcarrier_den = signal.dots;
  params.pixel_hz = (signal.pal ? kPalCarrier : kNtscCarrier) * dots_per_cycle;
  params.luma_hz = signal.pal ? 3'000'000.0 : 2'800'000.0;
  params.chroma_hz = 800'000.0;
  params.delay_line = signal.pal;
  params.chroma_scale = 1.0f;
  if (dots_per_cycle > 3.0) { // dots finer than the signal: as far as two of the usual ones
    params.chroma_band_pixels = static_cast<float>(dots_per_cycle);
  }
  return params;
}

} // namespace

const std::uint32_t* RgbTelevision::show(const std::uint32_t* picture, int width, int height, int pitch,
                                         const Signal& signal) {
  if (signal != signal_) {
    signal_ = signal;
    decoder_.set_params(settings(signal));
  }
  const auto size = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
  y_.resize(size);
  u_.resize(size);
  v_.resize(size);
  shown_.resize(size);
  // the colour differences as the decoder takes them: U and V over the largest that each can be
  constexpr float kU = 0.493111f / 1.772f, kV = 0.877283f / 1.402f;
  std::size_t at = 0;
  for (int line = 0; line < height; ++line) {
    const std::uint32_t* const from = picture + static_cast<std::ptrdiff_t>(line) * pitch;
    for (int dot = 0; dot < width; ++dot, ++at) {
      const float red = static_cast<float>(from[dot] >> 16 & 0xFF) / 255.0f;
      const float green = static_cast<float>(from[dot] >> 8 & 0xFF) / 255.0f;
      const float blue = static_cast<float>(from[dot] & 0xFF) / 255.0f;
      const float luma = 0.299f * red + 0.587f * green + 0.114f * blue;
      y_[at] = luma;
      u_[at] = (blue - luma) * kU;
      v_[at] = (red - luma) * kV;
    }
  }
  decoder_.decode(y_.data(), u_.data(), v_.data(), width, height, width, 0.0, 0.0, false, shown_.data(), width);
  return shown_.data();
}

} // namespace vitrine::devices
