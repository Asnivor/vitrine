// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/pssj/pssj_dac.h"

#include <algorithm>
#include <array>

namespace vitrine::devices {
namespace {

constexpr int kWaveSteps = 32;
constexpr int kLongestPeriod = 0x1000;
constexpr std::uint8_t kSilence = 0x80;
// "Programmable in 7 levels, with approximately 3 dB per level", of 256ths; 0 is none.
constexpr std::array<int, 8> kVolumes{0, 32, 45, 64, 91, 128, 181, 256};
// At the most, about what one of the chip's own tones has at its loudest.
constexpr int kLevelPerStep = 20;

} // namespace

void PssjDac::reset() {
  mode_ = 0;
  wave_ = 0;
  divider_low_ = 0;
  divider_high_ = 0;
  data_ = 0;
  next_ = 0;
  wave_step_ = 0;
  request_ = false;
  finished_ = false;
  tick_ = time_ + period();
}

int PssjDac::period() const {
  const int divider = (divider_high_ & 0x0F) << 8 | divider_low_;
  return divider == 0 ? kLongestPeriod : divider;
}

std::uint8_t PssjDac::read(int port) const {
  switch (port & 3) {
  case 0: {
    // The interrupt takes the place of the bit that clears it. The top bit says that a conversion is done.
    constexpr std::uint8_t kConverted = 0x80;
    const auto kept = static_cast<std::uint8_t>(mode_ & ~(kInterruptAllowed | kConverted));
    return static_cast<std::uint8_t>(kept | (finished_ ? kInterruptAllowed : 0) | kConverted);
  }
  case 1:
    if (function() == kSoundChannel) {
      return wave_;
    }
    return function() == kRecord ? kSilence : data_;
  case 2:
    return divider_low_;
  default:
    return divider_high_;
  }
}

void PssjDac::write(int port, std::uint8_t value) {
  switch (port & 3) {
  case 0: {
    const bool moved = moving();
    mode_ = value & 0x7F;
    if ((mode_ & kInterruptAllowed) == 0) {
      finished_ = false;
    }
    if (!moved && moving()) {
      next_ = data_;
      request_ = true;
      tick_ = time_ + period();
    } else if (!moving()) {
      request_ = false;
    }
    break;
  }
  case 1:
    if (function() == kSoundChannel) {
      wave_ = value;
    } else if (function() == kDirect) {
      data_ = next_ = value;
    }
    break;
  case 2:
    divider_low_ = value;
    break;
  default:
    divider_high_ = value;
    break;
  }
}

void PssjDac::dma_write(std::uint8_t value) {
  next_ = value;
  request_ = false;
}

std::uint8_t PssjDac::dma_read() {
  request_ = false;
  return kSilence;
}

void PssjDac::terminal_count() {
  if (moving() && (mode_ & kInterruptAllowed) != 0) {
    finished_ = true;
  }
}

// The sound channel's wave: a pulse of 2 to 16 of the 32 steps, a ramp, or a triangle.
int PssjDac::wave() const {
  switch (wave_ >> 6) {
  case 0:
    return wave_step_ < 2 * ((wave_ & 7) + 1) ? 0xFF : 0;
  case 1:
    return wave_step_ << 3;
  case 2:
    return (wave_step_ < kWaveSteps / 2 ? wave_step_ : kWaveSteps - 1 - wave_step_) << 4;
  default:
    return 0;
  }
}

int PssjDac::level() const {
  const int volume = kVolumes[static_cast<std::size_t>(divider_high_ >> 5)];
  const int value = function() == kSoundChannel ? wave() : function() == kDirect ? data_ : 0;
  return value * volume * kLevelPerStep / 256;
}

void PssjDac::step() {
  if (function() == kSoundChannel) {
    wave_step_ = static_cast<std::uint8_t>((wave_step_ + 1) % kWaveSteps);
  } else if (moving()) {
    data_ = next_;
    request_ = true;
  }
}

void PssjDac::run_to(std::int64_t time, StereoSynth& synth, std::int64_t frame_start) {
  const auto hear = [&](std::int64_t at) {
    const int now = level();
    if (now != heard_) {
      synth.add_delta(static_cast<std::uint32_t>(std::max<std::int64_t>(0, at - frame_start)), now - heard_,
                      now - heard_);
      heard_ = now;
    }
  };
  hear(time_); // what has been written since
  if (function() != kSoundChannel && !moving()) {
    // The divider has nothing to show.
    time_ = std::max(time_, time);
    tick_ = time_ + period();
    return;
  }
  while (tick_ <= time) {
    step();
    hear(tick_);
    tick_ += period();
  }
  time_ = std::max(time_, time);
}

void PssjDac::sync_state(emu::StateArchive& archive) {
  archive.section("PssjDac", 1, [&] {
    archive.sync("mode", mode_);
    archive.sync("wave", wave_);
    archive.sync("divider_low", divider_low_);
    archive.sync("divider_high", divider_high_);
    archive.sync("data", data_);
    archive.sync("next", next_);
    archive.sync("wave_step", wave_step_);
    archive.sync("request", request_);
    archive.sync("finished", finished_);
    archive.sync("time", time_);
    archive.sync("tick", tick_);
    archive.sync("heard", heard_);
  });
}

} // namespace vitrine::devices
