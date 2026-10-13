// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/audio_output.h"

#include "emu/types.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace vitrine::frontend {

namespace {

constexpr int kBytesPerSample = 2 * emu::kAudioChannels;

} // namespace

AudioOutput::AudioOutput(int buffer_ms)
    : drc_(emu::kAudioSampleRate), buffer_samples_(static_cast<int>(emu::kAudioSampleRate) * buffer_ms / 1000) {
  if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
    SDL_Log("Vitrine: audio unavailable: %s", SDL_GetError());
    return;
  }
  const SDL_AudioSpec spec{SDL_AUDIO_S16LE, emu::kAudioChannels, static_cast<int>(emu::kAudioSampleRate)};
  stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
  if (stream_ == nullptr) {
    SDL_Log("Vitrine: could not open the audio device: %s", SDL_GetError());
    return;
  }
  drc_.set_max_deficit(buffer_samples_);
  log_ = SDL_getenv("VITRINE_AUDIO_LOG") != nullptr;
  SDL_ResumeAudioStreamDevice(stream_);
  const char* name = SDL_GetAudioDeviceName(SDL_GetAudioStreamDevice(stream_));
  SDL_Log("Vitrine: audio %s via %s, %d ms buffer", name != nullptr ? name : "(default device)",
          SDL_GetCurrentAudioDriver(), buffer_ms);
}

AudioOutput::~AudioOutput() {
  if (stream_ != nullptr) {
    SDL_Log("Vitrine: audio underruns this session: %d", underruns_);
    SDL_DestroyAudioStream(stream_);
  }
  SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void AudioOutput::begin(Rational refresh_rate) {
  const double per_frame = static_cast<double>(emu::kAudioSampleRate) * static_cast<double>(refresh_rate.den) /
                           static_cast<double>(refresh_rate.num);
  samples_per_frame_ = static_cast<int>(std::lround(per_frame));
  drc_.set_advertised_samples_per_frame(per_frame);
  silence();
}

int AudioOutput::queued_samples() const { return SDL_GetAudioStreamQueued(stream_) / kBytesPerSample; }

void AudioOutput::push_frame(std::span<const std::int16_t> samples) {
  if (stream_ != nullptr) {
    drc_.push_frame(samples);
  }
}

void AudioOutput::update() {
  if (stream_ == nullptr) {
    return;
  }
  int queued = queued_samples();
  if (!primed_ || queued == 0) {
    // Start-up, or the device ran dry: pre-fill with silence leaving room for one frame, so the
    // first real audio lands on a cushion instead of underrunning again straight away.
    if (primed_) {
      ++underruns_;
      drc_.on_volatility();
    }
    const int fill = std::max(buffer_samples_ - samples_per_frame_ - queued, 0);
    const std::vector<std::int16_t> zeros(static_cast<std::size_t>(fill) * emu::kAudioChannels, 0);
    SDL_PutAudioStreamData(stream_, zeros.data(), fill * kBytesPerSample);
    queued += fill;
    primed_ = true;
  }
  const auto out = drc_.pull(std::max(buffer_samples_ - queued, 0));
  if (!out.empty()) {
    SDL_PutAudioStreamData(stream_, out.data(), static_cast<int>(out.size() * sizeof(std::int16_t)));
  }
  if (log_) {
    // VITRINE_AUDIO_LOG=1: once a second, how full the device was and how much went in.
    ++log_updates_;
    log_min_queued_ = std::min(log_min_queued_, queued);
    log_pushed_ += static_cast<int>(out.size() / emu::kAudioChannels);
    const Uint64 now = SDL_GetTicksNS();
    if (now - log_start_ >= 1'000'000'000) {
      SDL_Log("Vitrine: audio: %d updates, %d samples queued in, min queue %d, underruns %d", log_updates_,
              log_pushed_, log_min_queued_, underruns_);
      log_start_ = now;
      log_updates_ = 0;
      log_pushed_ = 0;
      log_min_queued_ = 1 << 30;
    }
  }
}

void AudioOutput::push_direct(std::span<const std::int16_t> samples) {
  if (stream_ != nullptr && !samples.empty()) {
    SDL_PutAudioStreamData(stream_, samples.data(), static_cast<int>(samples.size() * sizeof(std::int16_t)));
    primed_ = true;
  }
}

void AudioOutput::push_racing(std::span<const std::int16_t> samples) {
  if (stream_ == nullptr || samples.empty()) {
    return;
  }
  const int frames = static_cast<int>(samples.size()) / emu::kAudioChannels;
  const int queued = queued_samples();
  if (queued + frames > buffer_samples_) {
    racing_gap_ = true;
    return;
  }
  racing_.assign(samples.begin(), samples.end());
  const int fade = std::min(static_cast<int>(emu::kAudioSampleRate) / 500, frames / 2);  // 2 ms
  const auto ramp = [&](int frame, float gain) {
    for (int c = 0; c < emu::kAudioChannels; ++c) {
      auto& s = racing_[static_cast<std::size_t>(frame * emu::kAudioChannels + c)];
      s = static_cast<std::int16_t>(static_cast<float>(s) * gain);
    }
  };
  if (racing_gap_) {
    for (int i = 0; i < fade; ++i) {
      ramp(i, static_cast<float>(i) / static_cast<float>(fade));
    }
  }
  // the next frame won't fit: end this run quietly rather than with a click
  racing_gap_ = queued + 2 * frames > buffer_samples_;
  if (racing_gap_) {
    for (int i = 0; i < fade; ++i) {
      ramp(frames - 1 - i, static_cast<float>(i) / static_cast<float>(fade));
    }
  }
  SDL_PutAudioStreamData(stream_, racing_.data(), static_cast<int>(racing_.size() * sizeof(std::int16_t)));
  drc_.on_volatility();
  primed_ = true;
}

void AudioOutput::silence() {
  if (stream_ == nullptr) {
    return;
  }
  SDL_ClearAudioStream(stream_);
  drc_.discard();
  primed_ = false;
  racing_gap_ = true;
}

void AudioOutput::set_volume(float gain) {
  if (stream_ != nullptr) {
    SDL_SetAudioStreamGain(stream_, std::clamp(gain, 0.0f, 1.0f));
  }
}

} // namespace vitrine::frontend
