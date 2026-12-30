// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/trs/vis.cpp (vis_audio_device), copyright-holders Carl

#include "cores/vis/pcm.h"

#include <span>

namespace vitrine::cores::vis {

namespace {

constexpr int kEnded = 0x04; // in the control port
constexpr int kInterruptOn = 0x02;

// Half a decibel a step, 63 the loudest, in 65536ths.
constexpr std::array<int, 64> kLevels = [] {
  constexpr double kStep = 0.94406087628592339; // 10 to the power of -0.5/20
  std::array<int, 64> levels{};
  double level = 65536.0;
  for (std::size_t index = levels.size(); index-- > 0;) {
    levels[index] = static_cast<int>(level);
    level *= kStep;
  }
  return levels;
}();

} // namespace

void Pcm::reset() {
  mixers_ = {};
  mode_ = control_ = source_ = 0;
  count_ = done_ = 0;
  words_ = place_ = 0;
  left_ = right_ = 0;
  interrupt_ = false;
  event_ = kNever;
}

std::uint8_t Pcm::read(int port) {
  switch (port) {
  case 0x0:
  case 0x9: {
    const std::uint8_t value = port == 0 ? mode_ : control_;
    interrupt_ = false;
    control_ &= static_cast<std::uint8_t>(~kEnded);
    return value;
  }
  case 0x2:
  case 0x4: {
    const Mixer& mixer = mixers_[port == 2 ? 0 : 1];
    return mixer.channels[mixer.control & 3].level;
  }
  case 0x3:
  case 0x5: {
    const Mixer& mixer = mixers_[port == 3 ? 0 : 1];
    const std::size_t channel = mixer.control & 3;
    return static_cast<std::uint8_t>(channel | (mixer.channels[channel].on ? 4 : 0));
  }
  case 0x8:
    return source_;
  case 0xC:
    return static_cast<std::uint8_t>(count_);
  case 0xE:
    return static_cast<std::uint8_t>(count_ >> 8);
  default:
    return 0;
  }
}

void Pcm::write(int port, std::uint8_t value, std::int64_t time) {
  switch (port) {
  case 0x0: {
    const bool changed = value != mode_;
    mode_ = value;
    if (!running()) {
      event_ = kNever;
    } else if (changed) {
      words_ = place_ = 0;
      event_ = time + (period_ << (mode_ >> 5 & 3));
    }
    break;
  }
  case 0x2:
  case 0x4: {
    Mixer& mixer = mixers_[port == 2 ? 0 : 1];
    mixer.channels[mixer.control & 3].level = value & 0x3F;
    break;
  }
  case 0x3:
  case 0x5: {
    Mixer& mixer = mixers_[port == 3 ? 0 : 1];
    mixer.control = value;
    mixer.channels[value & 3].on = (value & 4) != 0;
    break;
  }
  case 0x8:
    source_ = value;
    break;
  case 0x9:
    control_ = value;
    break;
  case 0xC:
    count_ = static_cast<std::uint16_t>((count_ & 0xFF00) | value);
    done_ = 0;
    break;
  case 0xE:
    count_ = static_cast<std::uint16_t>((count_ & 0x00FF) | value << 8);
    done_ = 0;
    break;
  default:
    break;
  }
}

void Pcm::dma_write(std::uint16_t value) {
  if (words_ < words_wanted()) {
    samples_[static_cast<std::size_t>(words_++)] = value;
    ++done_;
  }
}

void Pcm::step() {
  event_ += period_ << (mode_ >> 5 & 3);
  if (words_ < words_wanted()) {
    return; // the memory is late
  }
  const std::uint16_t word = samples_[static_cast<std::size_t>(place_ >> 1)];
  const auto from_byte = [](int value) { return ((value & 0xFF) - 0x80) * 0x100; };
  if (wide()) {
    left_ = static_cast<std::int16_t>(mono() ? word : samples_[0]);
    right_ = static_cast<std::int16_t>(mono() ? word : samples_[1]);
    place_ += mono() ? 2 : 4;
  } else if (mono()) {
    left_ = right_ = from_byte((place_ & 1) != 0 ? word >> 8 : word);
    ++place_;
  } else {
    left_ = from_byte(word);
    right_ = from_byte(word >> 8);
    place_ += 2;
  }
  if (place_ < words_wanted() * 2) {
    return;
  }
  place_ = 0;
  words_ = 0;
  if (done_ >= count_) {
    done_ = 0;
    control_ |= kEnded;
    interrupt_ = interrupt_ || (control_ & kInterruptOn) != 0;
  }
}

std::array<int, 2> Pcm::output() const {
  const auto mixed = [this](int sample, std::size_t channel) {
    const Channel& level = mixers_[1].channels[channel];
    return level.on ? static_cast<int>(static_cast<std::int64_t>(sample) * kLevels[level.level] / 65536) : 0;
  };
  return {mixed(left_, 0), mixed(right_, 1)};
}

void Pcm::sync_state(emu::StateArchive& archive) {
  archive.section("vis_pcm", 1, [&] {
    archive.sync("event", event_);
    for (Mixer& mixer : mixers_) {
      for (Channel& channel : mixer.channels) {
        archive.sync("level", channel.level);
        archive.sync("on", channel.on);
      }
      archive.sync("mixer_control", mixer.control);
    }
    archive.sync("mode", mode_);
    archive.sync("control", control_);
    archive.sync("source", source_);
    archive.sync("count", count_);
    archive.sync("done", done_);
    archive.sync_array("samples", std::span(samples_));
    archive.sync("words", words_);
    archive.sync("place", place_);
    archive.sync("left", left_);
    archive.sync("right", right_);
    archive.sync("interrupt", interrupt_);
  });
}

} // namespace vitrine::cores::vis
