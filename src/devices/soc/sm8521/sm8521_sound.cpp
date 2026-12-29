// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/soc/sm8521/sm8521_sound.h"

#include <algorithm>
#include <limits>
#include <span>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kOn = 0x80, kDirect = 0x08, kChannels = 0x07;
constexpr unsigned kControl = 0x40, kDirectValue = 0x4E, kWaves = 0x60, kWavesEnd = 0x80;
constexpr std::uint8_t kVolumeBits = 0x1F;

} // namespace

void Sm8521Sound::power_on() { *this = Sm8521Sound{}; }

void Sm8521Sound::advance(int clocks) {
  constexpr unsigned kSteps = 32;
  if ((control_ & kChannels) == 0) {
    return;
  }
  for (std::size_t index = 0; index < channels_.size(); ++index) {
    Channel& channel = channels_[index];
    if (!runs(index)) {
      continue;
    }
    const int period = std::max<int>(channel.period, 1);
    channel.counted += clocks;
    const int passed = channel.counted / period;
    channel.counted -= passed * period;
    if (index != kNoise) {
      steps_[index] = static_cast<std::uint8_t>((steps_[index] + static_cast<unsigned>(passed)) % kSteps);
      continue;
    }
    for (int step = 0; step < passed; ++step) { // how it is made isn't known
      const unsigned bit = (noise_ ^ noise_ >> 1U) & 1U;
      noise_ = static_cast<std::uint16_t>(noise_ >> 1 | bit << 14);
    }
  }
}

int Sm8521Sound::until_change() const {
  int clocks = std::numeric_limits<int>::max();
  for (std::size_t index = 0; index < channels_.size(); ++index) {
    if (const Channel& channel = channels_[index]; runs(index)) {
      clocks = std::min(clocks, std::max<int>(channel.period, 1) - channel.counted);
    }
  }
  return std::max(clocks, 1); // a shorter period may have been written
}

int Sm8521Sound::level() const {
  constexpr int kMiddle = 128, kMost = 255, kWider = 16;
  if ((control_ & kOn) == 0) {
    return kMiddle;
  }
  if ((control_ & kChannels) == 0) {
    return (control_ & kDirect) != 0 ? direct_ : kMiddle;
  }
  int sum = 0;
  for (std::size_t index = 0; index < channels_.size(); ++index) {
    if (!runs(index)) {
      continue;
    }
    int sample = 0;
    if (index == kNoise) {
      sample = (noise_ & 1) != 0 ? 7 : -8;
    } else { // the lower half first
      const std::uint8_t two = waves_[index][steps_[index] >> 1];
      sample = (((steps_[index] & 1) != 0 ? two >> 4 : two & 15) ^ 8) - 8;
    }
    sum += sample * kWider * channels_[index].volume;
  }
  return std::clamp(kMiddle + (sum >> 5), 0, kMost);
}

std::uint8_t Sm8521Sound::read(unsigned index) const {
  if (index >= kWaves && index < kWavesEnd) { // out of reach while it is played
    const std::size_t channel = index >> 4 & 1;
    return runs(channel) ? std::uint8_t{0} : waves_[channel][index & 15];
  }
  switch (index) {
  case kControl:
    return control_;
  case 0x42:
  case 0x44:
  case 0x4A:
    return channels_[index == 0x4A ? kNoise : (index >> 1 & 3) - 1].volume;
  case 0x46:
  case 0x48:
  case 0x4C:
    return static_cast<std::uint8_t>(channels_[index == 0x4C ? kNoise : (index - 0x46) >> 1].period >> 8);
  case 0x47:
  case 0x49:
  case 0x4D:
    return static_cast<std::uint8_t>(channels_[index == 0x4D ? kNoise : (index - 0x47) >> 1].period & 0xFF);
  case kDirectValue:
    return direct_;
  default:
    return 0;
  }
}

void Sm8521Sound::write(unsigned index, std::uint8_t value) {
  constexpr std::uint16_t kUpper = 0x0F00, kLower = 0x00FF;
  if (index >= kWaves && index < kWavesEnd) {
    if (const std::size_t channel = index >> 4 & 1; !runs(channel)) {
      waves_[channel][index & 15] = value;
    }
    return;
  }
  switch (index) {
  case kControl:
    control_ = value & (kOn | kDirect | kChannels);
    break;
  case 0x42:
  case 0x44:
  case 0x4A:
    channels_[index == 0x4A ? kNoise : (index >> 1 & 3) - 1].volume = value & kVolumeBits;
    break;
  case 0x46:
  case 0x48:
  case 0x4C: {
    std::uint16_t& period = channels_[index == 0x4C ? kNoise : (index - 0x46) >> 1].period;
    period = static_cast<std::uint16_t>((value << 8 & kUpper) | (period & kLower));
    break;
  }
  case 0x47:
  case 0x49:
  case 0x4D: {
    std::uint16_t& period = channels_[index == 0x4D ? kNoise : (index - 0x47) >> 1].period;
    period = static_cast<std::uint16_t>((period & kUpper) | value);
    break;
  }
  case kDirectValue:
    direct_ = value;
    break;
  default:
    break;
  }
}

void Sm8521Sound::sync_state(emu::StateArchive& archive) {
  archive.section("sm8521_sound", 1, [&] {
    archive.sync("control", control_);
    archive.sync("direct", direct_);
    for (Channel& channel : channels_) {
      archive.sync("volume", channel.volume);
      archive.sync("period", channel.period);
      archive.sync("counted", channel.counted);
    }
    for (auto& wave : waves_) {
      archive.sync_array("wave", std::span(wave));
    }
    archive.sync_array("steps", std::span(steps_));
    archive.sync("noise", noise_);
  });
  for (std::uint8_t& step : steps_) {
    step &= 31;
  }
}

} // namespace vitrine::devices
