// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.Common/Sound/Utilities/SoundOutputProvider.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/audio_rate_controller.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace vitrine::host {

namespace {

constexpr int kUsableHistoryLength = 20;
constexpr int kMaxHistoryLength = 60;
constexpr int kSoftCorrectionLength = 240;
constexpr int kMaxConsecutiveEmptyFrames = 1;
constexpr int kBaseRateUsableHistoryLength = 60;
constexpr int kBaseRateMaxHistoryLength = 300;
constexpr int kMinResamplingDistance = 3;
constexpr double kPowerMeanExponent = 0.6;

template <class T>
void push_history(std::deque<T>& history, T value, std::size_t max_length) {
  history.push_back(value);
  while (history.size() > max_length) {
    history.pop_front();
  }
}

double average(const std::deque<int>& values) {
  return static_cast<double>(std::accumulate(values.begin(), values.end(), 0LL)) / static_cast<double>(values.size());
}

// A signed power mean: less swayed by single outliers than the arithmetic mean.
double power_mean(const std::deque<int>& values, double power) {
  double sum = 0;
  for (const int v : values) {
    const double magnitude = std::pow(std::abs(static_cast<double>(v)), power);
    sum += v < 0 ? -magnitude : magnitude;
  }
  const double x = sum / static_cast<double>(values.size());
  const double result = std::pow(std::abs(x), 1.0 / power);
  return x < 0 ? -result : result;
}

bool any(const std::deque<bool>& values) { return std::find(values.begin(), values.end(), true) != values.end(); }

} // namespace

AudioRateController::AudioRateController(std::uint32_t sample_rate)
    : sample_rate_(static_cast<int>(sample_rate)),
      soft_threshold_(5 * sample_rate_ / 1000),
      startup_max_surplus_deficit_(10 * sample_rate_ / 1000),
      max_surplus_(50 * sample_rate_ / 1000) {}

void AudioRateController::set_advertised_samples_per_frame(double samples) {
  if (samples != advertised_samples_per_frame_) {
    base_samples_per_frame_.clear();
    advertised_samples_per_frame_ = samples;
  }
}

void AudioRateController::on_volatility() {
  extra_history_.clear();
  output_history_.clear();
  hard_correction_history_.clear();
}

void AudioRateController::discard() {
  buffer_.clear();
  on_volatility();
  consecutive_empty_frames_ = 0;
  empty_frame_correction_history_.clear();
  base_samples_per_frame_.clear();
  rounding_error_ = 0;
}

double AudioRateController::soft_correction_scale() const {
  if (static_cast<int>(extra_history_.size()) < kUsableHistoryLength || any(hard_correction_history_)) {
    return 1.0;
  }
  const double offset = power_mean(extra_history_, kPowerMeanExponent);
  if (std::abs(offset) <= soft_threshold_) {
    return 1.0;
  }
  const double span = average(output_history_) * kSoftCorrectionLength;
  return span / (span + offset);
}

void AudioRateController::push_frame(std::span<const std::int16_t> samples) {
  double scale = soft_correction_scale();
  int count = static_cast<int>(samples.size() / 2);

  bool corrected_empty = false;
  if (count == 0) {
    ++consecutive_empty_frames_;
    if (consecutive_empty_frames_ > kMaxConsecutiveEmptyFrames) {
      // A core that has gone quiet (e.g. while loading) still needs to keep the device fed.
      const int silence = static_cast<int>(std::lround(advertised_samples_per_frame_));
      samples = resample(samples, silence);
      count = silence;
      corrected_empty = true;
    }
  } else {
    consecutive_empty_frames_ = 0;
  }
  push_history(empty_frame_correction_history_, corrected_empty, kMaxHistoryLength);

  push_history(base_samples_per_frame_, count, kBaseRateMaxHistoryLength);
  if (static_cast<int>(base_samples_per_frame_.size()) >= kBaseRateUsableHistoryLength &&
      !any(empty_frame_correction_history_)) {
    const double base_average = average(base_samples_per_frame_);
    if (base_average != 0.0) {
      scale *= advertised_samples_per_frame_ / base_average;
    }
  }

  const double exact = count * scale + rounding_error_;
  const int new_count = static_cast<int>(std::lround(exact));
  // Resampling by a sample or two is pointless (it averages out); accumulate it as rounding error
  // and only act on a meaningful difference.
  if (std::abs(new_count - count) >= kMinResamplingDistance) {
    samples = resample(samples, new_count);
    count = new_count;
  }
  // Insignificant per frame but not over time: ignoring it drifts ~22 ms/minute at 59.94 Hz.
  rounding_error_ = exact - count;

  if (count > 0) {
    push_into_buffer(samples.first(static_cast<std::size_t>(count) * 2));
  }
}

std::span<const std::int16_t> AudioRateController::pull(int ideal) {
  ideal = std::max(ideal, 0);
  int buffered_count = buffered();
  int extra = buffered_count - ideal;
  const bool warmed_up = static_cast<int>(extra_history_.size()) >= kUsableHistoryLength;
  const int max_deficit = warmed_up ? max_deficit_ : std::min(startup_max_surplus_deficit_, max_deficit_);
  const int max_surplus = warmed_up ? max_surplus_ : std::min(startup_max_surplus_deficit_, max_surplus_);

  bool hard_corrected = false;
  if (extra < -max_deficit) {
    buffer_.insert(buffer_.end(), static_cast<std::size_t>(-extra) * 2, std::int16_t{0});
    hard_corrected = true;
  } else if (extra > max_surplus) {
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(extra) * 2);
    hard_corrected = true;
  }

  buffered_count = buffered();
  extra = buffered_count - ideal;
  const int output_count = std::min(ideal, buffered_count);

  push_history(extra_history_, extra, kMaxHistoryLength);
  push_history(output_history_, output_count, kMaxHistoryLength);
  push_history(hard_correction_history_, hard_corrected, kMaxHistoryLength);

  output_.assign(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(output_count) * 2);
  buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(output_count) * 2);
  return output_;
}

void AudioRateController::push_into_buffer(std::span<const std::int16_t> samples) {
  buffer_.insert(buffer_.end(), samples.begin(), samples.end());
}

// Linear interpolation. Not textbook audio resampling, but the stretch ratios here are tiny
// (fractions of a percent) and it sounds clean.
std::span<const std::int16_t> AudioRateController::resample(std::span<const std::int16_t> in, int out_count) {
  const int in_count = static_cast<int>(in.size() / 2);
  if (in_count == out_count) {
    return in;
  }
  if (in.data() == resampled_.data()) {  // resampling our own previous output
    scratch_.assign(in.begin(), in.end());
    in = scratch_;
  }
  resampled_.assign(static_cast<std::size_t>(std::max(out_count, 0)) * 2, 0);
  if (in_count == 0 || out_count <= 0) {
    return resampled_;
  }
  for (int o = 0; o < out_count; ++o) {
    const double pos = out_count == 1 ? 0.0 : static_cast<double>(o) / (out_count - 1) * (in_count - 1);
    const int i0 = static_cast<int>(pos);
    const int i1 = std::min(i0 + 1, in_count - 1);
    const double w1 = pos - i0;
    const double w0 = 1.0 - w1;
    for (int c = 0; c < 2; ++c) {
      const double v = in[static_cast<std::size_t>(i0) * 2 + c] * w0 + in[static_cast<std::size_t>(i1) * 2 + c] * w1;
      resampled_[static_cast<std::size_t>(o) * 2 + c] = static_cast<std::int16_t>(std::lround(std::clamp(v, -32768.0, 32767.0)));
    }
  }
  return resampled_;
}

} // namespace vitrine::host
