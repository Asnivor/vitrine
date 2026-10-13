// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/rational.h"
#include "host/audio_rate_controller.h"

#include <SDL3/SDL.h>

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::frontend {

// The sound card: an SDL push-model audio stream at the system rate (48 kHz s16 stereo), fed through
// host::AudioRateController so the emulated machine's audio neither underruns nor piles up.
// The wall clock paces emulation (plan §10); this only follows.
class AudioOutput {
public:
  explicit AudioOutput(int buffer_ms = 80);
  ~AudioOutput();
  AudioOutput(const AudioOutput&) = delete;
  AudioOutput& operator=(const AudioOutput&) = delete;

  [[nodiscard]] bool available() const { return stream_ != nullptr; }

  // A new machine (or refresh rate) starts.
  void begin(Rational refresh_rate);
  // One emulated frame's audio.
  void push_frame(std::span<const std::int16_t> samples);
  // Once per loop pass in which at least one frame ran: tops the device up.
  void update();
  // Audio throttle: the device's own clock paces emulation, so samples go straight to it with no
  // rate control. queued() is how much is waiting to play.
  void push_direct(std::span<const std::int16_t> samples);
  [[nodiscard]] int queued() const { return stream_ != nullptr ? queued_samples() : 0; }
  // Away from normal speed (unthrottled, turbo, fast-forward, another speed): a frame plays whole,
  // at its own pitch, when the device has room for it, and the frames in between are dropped. Choppy,
  // as in BizHawk, but heard. Each run of frames is faded in and out to soften the joins.
  [[nodiscard]] bool racing_room() const {
    return stream_ != nullptr && queued_samples() + samples_per_frame_ <= buffer_samples_;
  }
  void push_racing(std::span<const std::int16_t> samples);
  [[nodiscard]] int buffer_samples() const { return buffer_samples_; }
  // Stop sounding (pause, menu, launcher) and drop whatever is queued.
  void silence();
  // Something discontinuous happened (fast-forward, rewind): don't learn from it.
  void on_volatility() { drc_.on_volatility(); }

  void set_volume(float gain);

  // Times the device ran dry while playing (not counting deliberate silence). Logged on exit.
  [[nodiscard]] int underruns() const { return underruns_; }

private:
  [[nodiscard]] int queued_samples() const;

  SDL_AudioStream* stream_ = nullptr;
  host::AudioRateController drc_;
  int buffer_samples_;
  int samples_per_frame_ = 0;
  bool primed_ = false;
  int underruns_ = 0;
  bool log_ = false;
  Uint64 log_start_ = 0;
  int log_updates_ = 0;
  int log_pushed_ = 0;
  int log_min_queued_ = 1 << 30;
  bool racing_gap_ = true;              // the last racing frame was faded out (or dropped)
  std::vector<std::int16_t> racing_;    // scratch for push_racing
};

} // namespace vitrine::frontend
