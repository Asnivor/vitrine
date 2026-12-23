// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

struct SDL_AudioStream;

namespace vitrine::frontend {

// Plays one sound at a time, for the media tool: a tape's block, a tune. The sound device is opened for the first.
class SoundPlayer {
public:
  SoundPlayer() = default;
  ~SoundPlayer();
  SoundPlayer(const SoundPlayer&) = delete;
  SoundPlayer& operator=(const SoundPlayer&) = delete;

  // Throws std::runtime_error if there is no sound device.
  void play(const std::vector<std::int16_t>& samples, int channels, int rate);
  void stop();
  [[nodiscard]] double played() const; // seconds of it so far; -1 once it is over, or if there is nothing

private:
  SDL_AudioStream* stream_ = nullptr;
  std::int64_t bytes_ = 0;
  double per_second_ = 1; // bytes
};

} // namespace vitrine::frontend
