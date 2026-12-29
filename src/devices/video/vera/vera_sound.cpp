// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2020 Frank van den Hoef
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45, src/vera_psg.c and
//               src/vera_pcm.c, 2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/vera/vera_sound.h"

#include <algorithm>
#include <cstddef>
#include <span>

namespace vitrine::devices {
namespace {

constexpr std::int64_t kDotClock = 25'000'000;

constexpr std::array<std::uint16_t, 64> kVoiceVolumes{
    0,   4,   8,   12,  16,  17,  18,  20,  21,  22,  23,  25,  26,  28,  30,  31,  33,  35,  37,  40,  42,  45,
    47,  50,  53,  56,  60,  63,  67,  71,  75,  80,  85,  90,  95,  101, 107, 113, 120, 127, 135, 143, 151, 160,
    170, 180, 191, 202, 214, 227, 241, 255, 270, 286, 303, 321, 341, 361, 382, 405, 429, 455, 482, 511};
constexpr std::array<std::uint8_t, 16> kSampleVolumes{0, 1, 2, 3, 4, 5, 6, 8, 11, 14, 18, 23, 30, 38, 49, 64};

enum Waveform : std::uint8_t { kPulse = 0, kSawtooth = 1, kTriangle = 2, kNoise = 3 };

constexpr std::uint32_t kPhaseMask = 0x1FFFF;
constexpr std::uint32_t kPhaseTop = 0x10000;

} // namespace

void VeraSound::reset() {
  voices_ = {};
  noise_state_ = 1;
  write_at_ = 0;
  read_at_ = 0;
  count_ = 0;
  control_ = 0;
  rate_ = 0;
  phase_ = 0;
  left_ = 0;
  right_ = 0;
}

void VeraSound::write_voice(int reg, std::uint8_t value) {
  Voice& voice = voices_[static_cast<std::size_t>((reg >> 2) & 15)];
  switch (reg & 3) {
  case 0:
    voice.frequency = static_cast<std::uint16_t>((voice.frequency & 0xFF00) | value);
    break;
  case 1:
    voice.frequency = static_cast<std::uint16_t>((voice.frequency & 0x00FF) | (value << 8));
    break;
  case 2:
    voice.right = (value & 0x80) != 0;
    voice.left = (value & 0x40) != 0;
    voice.volume = kVoiceVolumes[value & 0x3F];
    break;
  default:
    voice.width = value & 0x3F;
    voice.waveform = static_cast<std::uint8_t>(value >> 6);
    break;
  }
}

VeraSound::Output VeraSound::mix_voices() {
  Output sum;
  for (Voice& voice : voices_) {
    // The chip shifts its noise every clock and updates the voices one after the other, so two that take a value in the
    // same sample take different ones
    const int feedback = (noise_state_ >> 1) ^ (noise_state_ >> 2) ^ (noise_state_ >> 4) ^ (noise_state_ >> 15);
    noise_state_ = static_cast<std::uint16_t>((noise_state_ << 1) | (feedback & 1));

    const bool on = voice.left || voice.right;
    const std::uint32_t phase = on ? (voice.phase + voice.frequency) & kPhaseMask : 0;
    if ((voice.phase & kPhaseTop) != 0 && (phase & kPhaseTop) == 0) {
      voice.noise = static_cast<std::uint8_t>((noise_state_ >> 1) & 0x3F);
    }
    voice.phase = phase;
    if (!on) {
      continue;
    }

    const auto position = static_cast<int>(phase >> 10); // 0 to 127
    const int inverted_width = voice.width ^ 0x3F;
    int value = 0;
    switch (voice.waveform) {
    case kPulse:
      value = position > voice.width ? 0 : 0x3F;
      break;
    case kSawtooth:
      value = (position >> 1) ^ inverted_width;
      break;
    case kTriangle:
      value = ((phase & kPhaseTop) != 0 ? ~position & 0x3F : position & 0x3F) ^ inverted_width;
      break;
    default:
      value = voice.noise;
      break;
    }
    const int level = ((value - 0x20) * voice.volume) >> 3;
    if (voice.left) {
      sum.left += level;
    }
    if (voice.right) {
      sum.right += level;
    }
  }
  return sum;
}

void VeraSound::write_control(std::uint8_t value) {
  if ((value & 0x80) != 0) {
    write_at_ = 0;
    read_at_ = 0;
    count_ = 0;
  }
  control_ = value & 0x3F;
}

std::uint8_t VeraSound::read_control() const {
  const int full = count_ == static_cast<int>(queue_.size()) ? 0x80 : 0;
  const int empty = count_ == 0 ? 0x40 : 0;
  return static_cast<std::uint8_t>(control_ | full | empty);
}

void VeraSound::write_sample(std::uint8_t value) {
  if (count_ == static_cast<int>(queue_.size())) {
    return;
  }
  queue_[static_cast<std::size_t>(write_at_)] = value;
  write_at_ = (write_at_ + 1) % static_cast<int>(queue_.size());
  ++count_;
}

std::uint8_t VeraSound::take() {
  const std::uint8_t value = queue_[static_cast<std::size_t>(read_at_)];
  read_at_ = (read_at_ + 1) % static_cast<int>(queue_.size());
  --count_;
  return value;
}

std::int16_t VeraSound::take_word() {
  const int low = take();
  return static_cast<std::int16_t>(low | (take() << 8));
}

void VeraSound::step_samples() {
  const auto phase = static_cast<std::uint8_t>(phase_ + rate_);
  const bool next = ((phase ^ phase_) & 0x80) != 0;
  phase_ = phase;
  if (!next) {
    return;
  }
  if (count_ == 0) {
    left_ = 0;
    right_ = 0;
    return;
  }
  const bool stereo = (control_ & 0x10) != 0;
  const bool words = (control_ & 0x20) != 0;
  if (count_ < (stereo ? 2 : 1) * (words ? 2 : 1)) {
    // Not a whole sample: what there is goes, and the last one stays
    count_ = 0;
    read_at_ = write_at_;
    return;
  }
  const auto sample = [&] { return words ? take_word() : static_cast<std::int16_t>(take() << 8); };
  left_ = sample();
  right_ = stereo ? sample() : left_;
}

void VeraSound::run_to(std::int64_t dot) {
  while (next_sample_ <= dot) {
    Output output = mix_voices();
    step_samples();
    const int volume = kSampleVolumes[control_ & 0x0F];
    output.left += left_ * volume / 64;
    output.right += right_ * volume / 64;
    if (synth_ != nullptr && (output.left != output_.left || output.right != output_.right)) {
      const std::int64_t at = std::max<std::int64_t>(0, next_sample_ * synth_hz_ / kDotClock - frame_start_);
      synth_->add_delta(static_cast<std::uint32_t>(at), output.left - output_.left, output.right - output_.right);
      output_ = output;
    }
    next_sample_ += kSampleDots;
  }
}

void VeraSound::sync_state(emu::StateArchive& archive) {
  archive.section("VeraSound", 1, [&] {
    archive.sync("next_sample", next_sample_);
    archive.sync("output_left", output_.left);
    archive.sync("output_right", output_.right);
    for (Voice& voice : voices_) {
      archive.sync("frequency", voice.frequency);
      archive.sync("volume", voice.volume);
      archive.sync("left", voice.left);
      archive.sync("right", voice.right);
      archive.sync("width", voice.width);
      archive.sync("waveform", voice.waveform);
      archive.sync("noise", voice.noise);
      archive.sync("phase", voice.phase);
    }
    archive.sync("noise_state", noise_state_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("write_at", write_at_);
    archive.sync("read_at", read_at_);
    archive.sync("count", count_);
    archive.sync("control", control_);
    archive.sync("rate", rate_);
    archive.sync("sample_phase", phase_);
    archive.sync("sample_left", left_);
    archive.sync("sample_right", right_);
  });
}

} // namespace vitrine::devices
