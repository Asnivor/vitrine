// SPDX-License-Identifier: BSD-3-Clause AND MIT
// copyright-holders:Olivier Galibert,Aaron Giles
// Derived from: MAME @ db241df3f0 src/devices/sound/rf5c68.cpp and rf5c68.h
// Derived from: krikzz/mega-ed-pub @ 80708bec1c fpga/mapper/lib_mcd/pcm.sv (the RF5C164), Copyright (c) 2026 krikzz
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/sound/rf5c68/rf5c68.h"

#include <algorithm>
#include <limits>

namespace vitrine::devices {
namespace {

enum Register { kLevel, kPan, kStepLow, kStepHigh, kLoopLow, kLoopHigh, kStart, kControl, kChannelsOff };

constexpr int kFraction = 11;
constexpr std::uint32_t kPositionMask = (std::uint32_t{0x10000} << kFraction) - 1;
constexpr int kStop = 0xFF;                // the byte that ends a sound
constexpr int kOutputStep = 1 << (16 - 10); // the converter's 10 bits

} // namespace

void Rf5c68::reset() {
  channels_ = {};
  bank_ = 0;
  selected_ = 0;
  on_ = false;
  channels_off_ = 0xFF;
  banks_left_ = 0;
}

void Rf5c68::write(int reg, std::uint8_t value) {
  Channel& channel = channels_[static_cast<std::size_t>(selected_)];
  switch (reg) {
  case kLevel:
    channel.level = value;
    break;
  case kPan:
    channel.pan = value;
    break;
  case kStepLow:
    channel.step = static_cast<std::uint16_t>((channel.step & 0xFF00) | value);
    break;
  case kStepHigh:
    channel.step = static_cast<std::uint16_t>((channel.step & 0x00FF) | (value << 8));
    break;
  case kLoopLow:
    channel.loop = static_cast<std::uint16_t>((channel.loop & 0xFF00) | value);
    break;
  case kLoopHigh:
    channel.loop = static_cast<std::uint16_t>((channel.loop & 0x00FF) | (value << 8));
    break;
  case kStart:
    channel.start = value;
    if ((channels_off_ & (1 << selected_)) != 0 || (!on_ && part_ == Part::Rf5c164)) {
      channel.position = static_cast<std::uint32_t>(value) << (8 + kFraction);
    }
    break;
  case kControl:
    on_ = (value & 0x80) != 0;
    if (!on_ && part_ == Part::Rf5c164) {
      rewind();
    }
    if ((value & 0x40) != 0) { // MOD: the low bits pick a channel, or else the memory's bank
      selected_ = value & 7;
    } else {
      bank_ = static_cast<std::uint32_t>(value & 15) << 12;
    }
    break;
  case kChannelsOff:
    channels_off_ = value;
    for (std::size_t i = 0; i < channels_.size(); ++i) {
      if ((value & (1 << i)) != 0) {
        channels_[i].position = static_cast<std::uint32_t>(channels_[i].start) << (8 + kFraction);
      }
    }
    break;
  default:
    break;
  }
}

void Rf5c68::rewind() {
  for (Channel& channel : channels_) {
    channel.position = static_cast<std::uint32_t>(channel.start) << (8 + kFraction);
  }
}

std::uint8_t Rf5c68::read_address(int reg) const {
  const std::uint32_t address = channels_[static_cast<std::size_t>(reg >> 1 & 7)].position >> kFraction;
  return static_cast<std::uint8_t>((reg & 1) != 0 ? address >> 8 : address);
}

std::uint8_t Rf5c68::take_banks_left() {
  const std::uint8_t flags = banks_left_;
  banks_left_ = 0;
  return flags;
}

// A sample is worked out once the clock has passed its start.
std::int64_t Rf5c68::next_event() const {
  return playing() ? sample_at_ + 1 : std::numeric_limits<std::int64_t>::max();
}

void Rf5c68::leave_bank(std::uint32_t address) {
  banks_left_ = static_cast<std::uint8_t>(banks_left_ | (1 << ((address >> 13) & 7)));
}

// A stop code is found even where the pitch would step over it (Tsugaru, from Towns software).
bool Rf5c68::stop_ahead(const Channel& channel) const {
  const std::uint32_t from = channel.position >> kFraction;
  const std::uint32_t to = std::min<std::uint32_t>((channel.position + channel.step) >> kFraction, 0xFFFF);
  for (std::uint32_t address = from + 1; address < to; ++address) {
    if (memory_[address] == kStop) {
      return true;
    }
  }
  return false;
}

void Rf5c68::sample(Channel& channel, int& left, int& right) {
  std::uint32_t address = channel.position >> kFraction;
  int value = memory_[address];
  if (value == kStop) {
    if ((address & 0xFFF) == 0xFFF) {
      leave_bank(address); // a stop in a bank's last byte counts as leaving it (Strike Commander waits for that)
    }
    channel.position = static_cast<std::uint32_t>(channel.loop) << kFraction;
    address = channel.loop;
    value = memory_[address];
    if (value == kStop) {
      return; // silent until there is something at the loop's start
    }
  }
  const int magnitude = value & 0x7F;
  const int level_left = (magnitude * (channel.pan & 15) * channel.level) >> 5;
  const int level_right = (magnitude * (channel.pan >> 4) * channel.level) >> 5;
  if ((value & 0x80) != 0) {
    left += level_left;
    right += level_right;
  } else {
    left -= level_left;
    right -= level_right;
  }
  if (part_ == Part::Rf5c68 && channel.step >= (2 << kFraction) && stop_ahead(channel)) {
    channel.position = static_cast<std::uint32_t>(channel.loop) << kFraction;
    return;
  }
  channel.position = (channel.position + channel.step) & kPositionMask;
  const std::uint32_t next = channel.position >> kFraction;
  if (((next ^ address) & 0xF000) != 0) {
    leave_bank(address);
  }
}

void Rf5c68::run_to(std::int64_t clock, StereoSynth& synth, std::int64_t frame_start) {
  while (sample_at_ < clock) {
    int left = 0;
    int right = 0;
    if (playing()) {
      for (std::size_t i = 0; i < channels_.size(); ++i) {
        if ((channels_off_ & (1 << i)) == 0) {
          sample(channels_[i], left, right);
        }
      }
    } else if (left_ == 0 && right_ == 0) {
      // Nothing can sound before the next write.
      const std::int64_t samples = (clock - sample_at_ + kClocksPerSample - 1) / kClocksPerSample;
      sample_at_ += samples * kClocksPerSample;
      return;
    }
    left = std::clamp(left, -32768, 32767);
    right = std::clamp(right, -32768, 32767);
    if (part_ == Part::Rf5c68) {
      left &= ~(kOutputStep - 1);
      right &= ~(kOutputStep - 1);
    }
    left = left * gain_ / 256;
    right = right * gain_ / 256;
    // Whole seconds of the chip apart, so that a long session doesn't run over.
    const std::int64_t synth_time =
        sample_at_ / chip_clocks_ * synth_clocks_ + sample_at_ % chip_clocks_ * synth_clocks_ / chip_clocks_;
    const std::int64_t at = std::max<std::int64_t>(0, synth_time - frame_start);
    synth.add_delta(static_cast<std::uint32_t>(at), left - left_, right - right_);
    left_ = left;
    right_ = right;
    sample_at_ += kClocksPerSample;
  }
}

void Rf5c68::sync_state(emu::StateArchive& archive) {
  archive.section("rf5c68", 1, [&] {
    for (Channel& channel : channels_) {
      archive.sync("level", channel.level);
      archive.sync("pan", channel.pan);
      archive.sync("start", channel.start);
      archive.sync("step", channel.step);
      archive.sync("loop", channel.loop);
      archive.sync("position", channel.position);
    }
    archive.sync_array("memory", std::span(memory_));
    archive.sync("bank", bank_);
    archive.sync("selected", selected_);
    archive.sync("on", on_);
    archive.sync("channels_off", channels_off_);
    archive.sync("banks_left", banks_left_);
    archive.sync("sample_at", sample_at_);
    archive.sync("left", left_);
    archive.sync("right", right_);
    archive.sync("gain", gain_);
  });
}

} // namespace vitrine::devices
