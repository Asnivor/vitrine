// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "window/sound_player.h"

#include <SDL3/SDL.h>

#include <stdexcept>
#include <string>

namespace vitrine::frontend {

SoundPlayer::~SoundPlayer() { stop(); }

void SoundPlayer::play(const std::vector<std::int16_t>& samples, int channels, int rate) {
  stop();
  if (samples.empty()) {
    return;
  }
  if ((SDL_WasInit(SDL_INIT_AUDIO) == 0) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
    throw std::runtime_error(std::string("there is no sound: ") + SDL_GetError());
  }
  const SDL_AudioSpec spec{SDL_AUDIO_S16, channels, rate};
  stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
  if (stream_ == nullptr) {
    throw std::runtime_error(std::string("there is no sound: ") + SDL_GetError());
  }
  bytes_ = static_cast<std::int64_t>(samples.size() * sizeof(std::int16_t));
  per_second_ = static_cast<double>(rate) * channels * static_cast<double>(sizeof(std::int16_t));
  if (!SDL_PutAudioStreamData(stream_, samples.data(), static_cast<int>(bytes_)) || !SDL_FlushAudioStream(stream_) ||
      !SDL_ResumeAudioStreamDevice(stream_)) {
    const std::string why = SDL_GetError();
    stop();
    throw std::runtime_error("there is no sound: " + why);
  }
}

void SoundPlayer::stop() {
  if (stream_ != nullptr) {
    SDL_DestroyAudioStream(stream_); // the device it opened goes with it
    stream_ = nullptr;
  }
}

double SoundPlayer::played() const {
  if (stream_ == nullptr) {
    return -1;
  }
  const auto left = SDL_GetAudioStreamQueued(stream_);
  return left <= 0 ? -1 : static_cast<double>(bytes_ - left) / per_second_;
}

} // namespace vitrine::frontend
