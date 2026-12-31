// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream)
//               src/BizHawk.Emulation.Cores/Sound/BandLimitedSynth.cs, Sound/AY391x.cs (RemoveDC)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/sound/synth/band_limited_synth.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <numbers>

namespace vitrine::devices {

namespace {

constexpr int kPhases = 32;
constexpr int kWidth = 48;

constexpr float kKernel[kPhases][kWidth] = {
#include "devices/sound/synth/band_limited_synth_kernel.inc"
};

std::int16_t clamp16(double v) {
  return v >= 32767.0 ? std::int16_t{32767} : v <= -32768.0 ? std::int16_t{-32768} : static_cast<std::int16_t>(v);
}

// Doubles and floats are saved as their bit patterns: exact, so a reload continues identically.
void sync_double(emu::StateArchive& ar, std::string_view name, double& v) {
  auto bits = std::bit_cast<std::uint64_t>(v);
  ar.sync(name, bits);
  v = std::bit_cast<double>(bits);
}

} // namespace

BandLimitedSynth::BandLimitedSynth(int max_samples_per_frame)
    : deltas_(static_cast<std::size_t>(max_samples_per_frame + kWidth * 2 + 8), 0.0f) {}

void BandLimitedSynth::set_rates(double clock_rate, double sample_rate) { factor_ = sample_rate / clock_rate; }

void BandLimitedSynth::add_delta(std::uint32_t time, int delta) {
  if (delta != 0) {
    add_delta(place_of(time), delta);
  }
}

BandLimitedSynth::Place BandLimitedSynth::place_of(std::uint32_t time) const {
  const double pos = offset_ + time * factor_;
  const int index = static_cast<int>(pos);
  const int phase = static_cast<int>((pos - index) * kPhases);
  return {index < 0 ? 0 : index, phase < 0 ? 0 : phase >= kPhases ? kPhases - 1 : phase};
}

void BandLimitedSynth::add_delta(Place place, int delta) {
  if (place.index + kWidth >= static_cast<int>(deltas_.size())) {
    return;
  }
  const auto& kernel = kKernel[place.phase];
  float* d = deltas_.data() + place.index;
  const auto step = static_cast<float>(delta);
  for (int t = 0; t < kWidth; ++t) {
    d[t] += kernel[t] * step;
  }
}

void StereoSynth::add_delta(std::uint32_t time, int left, int right) {
  if ((left | right) == 0) {
    return;
  }
  const BandLimitedSynth::Place place = left_.place_of(time); // both channels are always at the same time
  if (left != 0) {
    left_.add_delta(place, left);
  }
  if (right != 0) {
    right_.add_delta(place, right);
  }
}

void BandLimitedSynth::end_frame(std::uint32_t time) { offset_ += time * factor_; }

void BandLimitedSynth::read_samples(std::int16_t* out, int count, int stride) {
  double sum = integrator_;
  for (int n = 0; n < count; ++n) {
    sum += deltas_[static_cast<std::size_t>(n)];
    out[static_cast<std::ptrdiff_t>(n) * stride] = clamp16(sum);
  }
  integrator_ = sum;
  std::copy(deltas_.begin() + count, deltas_.end(), deltas_.begin());
  std::fill(deltas_.end() - count, deltas_.end(), 0.0f);
  offset_ -= count;
}

void BandLimitedSynth::clear() {
  std::fill(deltas_.begin(), deltas_.end(), 0.0f);
  offset_ = 0;
  integrator_ = 0;
}

void BandLimitedSynth::sync_state(emu::StateArchive& ar, std::string_view tag) {
  ar.section(tag, 1, [&] {
    sync_double(ar, "offset", offset_);
    sync_double(ar, "integrator", integrator_);
    // Between frames only the kernel's tail can be pending: the first 2 x width deltas.
    std::array<std::uint32_t, kWidth * 2> pending{};
    for (std::size_t i = 0; i < pending.size(); ++i) {
      pending[i] = std::bit_cast<std::uint32_t>(deltas_[i]);
    }
    ar.sync_array("pending", std::span(pending));
    for (std::size_t i = 0; i < pending.size(); ++i) {
      deltas_[i] = std::bit_cast<float>(pending[i]);
    }
    std::fill(deltas_.begin() + static_cast<std::ptrdiff_t>(pending.size()), deltas_.end(), 0.0f);
  });
}

void StereoSynth::set_rates(double clock_rate, double sample_rate) {
  left_.set_rates(clock_rate, sample_rate);
  right_.set_rates(clock_rate, sample_rate);
  // A corner near 5 Hz: far below any machine's lowest note. At the usual 48 kHz the pole is a
  // constant, so the output does not depend on the platform's exp() (audio digests must match).
  dc_pole_ = sample_rate == 48000.0 ? 0x1.ffaa3ddc61fb0p-1 : std::exp(-2.0 * std::numbers::pi * 5.0 / sample_rate);
}

std::span<const std::int16_t> StereoSynth::end_frame(std::uint32_t time) {
  left_.end_frame(time);
  right_.end_frame(time);
  const int count = left_.samples_available();
  out_.resize(static_cast<std::size_t>(count) * 2);
  left_.read_samples(out_.data(), count, 2);
  right_.read_samples(out_.data() + 1, count, 2);
  // Every source swings from zero upwards, so the mix carries a standing offset that moves with
  // volume changes; on hardware the output capacitor removes it.
  for (std::size_t i = 0; i < out_.size(); i += 2) {
    const double in_l = out_[i];
    const double o_l = in_l - dc_in_l_ + dc_pole_ * dc_out_l_;
    dc_in_l_ = in_l;
    dc_out_l_ = o_l;
    out_[i] = clamp16(o_l);
    const double in_r = out_[i + 1];
    const double o_r = in_r - dc_in_r_ + dc_pole_ * dc_out_r_;
    dc_in_r_ = in_r;
    dc_out_r_ = o_r;
    out_[i + 1] = clamp16(o_r);
  }
  return out_;
}

void StereoSynth::clear() {
  left_.clear();
  right_.clear();
  dc_in_l_ = dc_out_l_ = dc_in_r_ = dc_out_r_ = 0;
}

void StereoSynth::sync_state(emu::StateArchive& ar) {
  ar.section("StereoSynth", 1, [&] {
    left_.sync_state(ar, "Left");
    right_.sync_state(ar, "Right");
    sync_double(ar, "dc_in_l", dc_in_l_);
    sync_double(ar, "dc_out_l", dc_out_l_);
    sync_double(ar, "dc_in_r", dc_in_r_);
    sync_double(ar, "dc_out_r", dc_out_r_);
  });
}

} // namespace vitrine::devices
