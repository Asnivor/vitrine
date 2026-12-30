// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.Common/Sound/Utilities/SoundOutputProvider.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <span>
#include <vector>

namespace vitrine::host {

// Dynamic rate control between a core's per-frame audio and a real-time output device
// (BizHawk's SoundOutputProvider, sync mode).
//
// The emulated machine's clock and the sound card's clock never agree exactly, and the display
// rarely matches the machine's refresh rate either, so audio would slowly underrun or pile up. This
// keeps the samples buffered here (beyond what the device already holds) at about zero:
//  - within +/-5 ms of target it leaves the audio untouched;
//  - outside that, a "soft" correction stretches or squeezes the audio by a tiny linear-resampling
//    ratio, spread over ~240 frames so it is inaudible;
//  - far outside it, a "hard" correction inserts silence or drops samples.
// It also learns the core's real samples-per-frame against the advertised rate and corrects for
// that, and carries rounding error forward so nothing drifts over hours.
//
// Vitrine's loop runs at the display rate and may run zero, one or several emulated frames per
// pass, so BizHawk's single GetSamples() is split in two: push_frame() once per emulated frame,
// pull() once per pass. The algorithm is otherwise unchanged.
//
// All counts are stereo sample frames; buffers are interleaved L/R s16.
class AudioRateController {
public:
  explicit AudioRateController(std::uint32_t sample_rate);

  // The most samples the device can be short before it audibly runs dry (its buffer size).
  void set_max_deficit(int samples) { max_deficit_ = samples; }
  // sample_rate / refresh rate: what the core claims to produce per frame.
  void set_advertised_samples_per_frame(double samples);

  // Adds one emulated frame's audio.
  void push_frame(std::span<const std::int16_t> samples);

  // Returns the audio to queue now. `ideal` is how much room the device has. The span is valid until
  // the next call.
  [[nodiscard]] std::span<const std::int16_t> pull(int ideal);

  // Underrun, fast-forward, rewind...: forget the correction history (it no longer describes a
  // steady state) without dropping audio.
  void on_volatility();
  // Drops everything: buffered audio, history and learned rate.
  void discard();

  [[nodiscard]] int buffered() const { return static_cast<int>(buffer_.size() / 2); }

private:
  void push_into_buffer(std::span<const std::int16_t> samples);
  std::span<const std::int16_t> resample(std::span<const std::int16_t> in, int out_count);
  [[nodiscard]] double soft_correction_scale() const;

  int sample_rate_;
  int soft_threshold_;
  int startup_max_surplus_deficit_;
  int max_surplus_;
  int max_deficit_ = 0;

  std::deque<std::int16_t> buffer_;
  std::vector<std::int16_t> output_;
  std::vector<std::int16_t> resampled_;
  std::vector<std::int16_t> scratch_;

  std::deque<int> extra_history_;
  std::deque<int> output_history_;
  std::deque<bool> hard_correction_history_;

  int consecutive_empty_frames_ = 0;
  std::deque<bool> empty_frame_correction_history_;
  double advertised_samples_per_frame_ = 0;
  std::deque<int> base_samples_per_frame_;
  double rounding_error_ = 0;
};

} // namespace vitrine::host
