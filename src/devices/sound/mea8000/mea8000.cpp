// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Antoine Mine
// Copyright (C) Antoine Mine' 2006
// Derived from: MAME @ db241df3f0 src/devices/sound/mea8000.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/sound/mea8000/mea8000.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace vitrine::devices {
namespace {

constexpr int kFilterRate = 8000; // the chip's clock by 480
constexpr int kOversampling = 8;
constexpr int kUnit = 512; // 1.0 in the tables

constexpr std::array<std::uint16_t, 32> kFrequency1 = {
    150, 162, 174, 188, 202, 217, 233, 250, 267, 286, 305, 325, 346, 368, 391, 415,
    440, 466, 494, 523, 554, 587, 622, 659, 698, 740, 784, 830, 880, 932, 988, 1047};
constexpr std::array<std::uint16_t, 32> kFrequency2 = {
    440,  466,  494,  523,  554,  587,  622,  659,  698,  740,  784,  830,  880,  932,  988,  1047,
    1100, 1179, 1254, 1337, 1428, 1528, 1639, 1761, 1897, 2047, 2214, 2400, 2609, 2842, 3105, 3400};
constexpr std::array<std::uint16_t, 8> kFrequency3 = {1179, 1337, 1528, 1761, 2047, 2400, 2842, 3400};
constexpr std::uint16_t kFrequency4 = 3500;
constexpr std::array<std::uint16_t, 4> kBandwidth = {726, 309, 125, 50};
constexpr std::array<std::uint16_t, 16> kAmplitude = {0,  8,   11,  16,  22,  31,  44,  62,
                                                      88, 125, 177, 250, 354, 500, 707, 1000};
constexpr int kNoiseCode = 16; // among the pitch's steps
constexpr std::array<std::int8_t, 32> kPitchStep = {0, 1,   2,   3,   4,   5,   6,   7,  8,  9,  10,
                                                    11, 12, 13,  14,  15,  0,   -15, -14, -13, -12, -11,
                                                    -10, -9, -8, -7,  -6,  -5,  -4,  -3,  -2,  -1};

constexpr std::uint8_t kStopBit = 0x10;
constexpr std::uint8_t kSetRepeat = 0x08;
constexpr std::uint8_t kRepeat = 0x04;

} // namespace

// The tables are whole numbers, and none of the values cut off here lies near one but those that are exact, so every
// platform's functions give the same.
Mea8000::Mea8000() {
  for (int index = 0; index < kTableSize; ++index) {
    const double part = static_cast<double>(index) / kFilterRate;
    const auto at = static_cast<std::size_t>(index);
    cosine_[at] = static_cast<std::int32_t>(2.0 * std::cos(2.0 * std::numbers::pi * part) * kUnit);
    width_[at] = static_cast<std::int32_t>(std::exp(-std::numbers::pi * part) * kUnit);
    width_twice_[at] = static_cast<std::int32_t>(std::exp(-2.0 * std::numbers::pi * part) * kUnit);
  }
  std::uint32_t seed = 1;
  for (std::int16_t& value : noise_) {
    seed = seed * 1103515245u + 12345u;
    value = static_cast<std::int16_t>(static_cast<int>(seed >> 16) % (2 * kUnit) - kUnit);
  }
}

void Mea8000::reset() {
  stop();
  frame_ = {};
  received_ = 0;
  repeats_ = false;
  length_ = 0;
  length_log_ = 0;
  position_ = 0;
  last_ = 0;
  current_ = 0;
  phase_ = 0;
  frequency_ = {};
  bandwidth_ = {};
  filtered_ = {};
  filtered_before_ = {};
  amplitude_ = {};
  pitch_ = {};
  noisy_ = false;
}

// A digital filter of the second order.
int Mea8000::filter(std::size_t index, int input) {
  const auto frequency = static_cast<std::size_t>(now(frequency_[index]));
  const auto width = static_cast<std::size_t>(now(bandwidth_[index]));
  const std::int64_t first = (cosine_[frequency] * width_[width]) / kUnit;
  const std::int64_t second = width_twice_[width];
  const std::int64_t back = (first * filtered_[index] - second * filtered_before_[index]) / kUnit;
  const auto next = static_cast<std::int32_t>(input + back);
  filtered_before_[index] = filtered_[index];
  filtered_[index] = next;
  return next;
}

int Mea8000::noise() {
  phase_ = (phase_ + 1) % static_cast<std::uint32_t>(kNoiseSize);
  return noise_[phase_];
}

int Mea8000::sawtooth() {
  phase_ = (phase_ + static_cast<std::uint32_t>(now(pitch_))) % static_cast<std::uint32_t>(kFilterRate);
  return static_cast<int>(phase_) * kUnit * 2 / kFilterRate - kUnit;
}

int Mea8000::compute() {
  int value = noisy_ ? noise() : sawtooth();
  value *= now(amplitude_) / 32;
  for (std::size_t index = 0; index < kFilters; ++index) {
    value = filter(index, value);
  }
  return std::clamp(value, -32767, 32767);
}

void Mea8000::shift_frame() {
  pitch_.from = pitch_.to;
  for (std::size_t index = 0; index < kFilters; ++index) {
    bandwidth_[index].from = bandwidth_[index].to;
    frequency_[index].from = frequency_[index].to;
  }
  amplitude_.from = amplitude_.to;
}

void Mea8000::decode_frame() {
  const int duration = (frame_[3] >> 5) & 3; // 8, 16, 32 or 64 ms
  const int code = frame_[3] & 0x1F;
  const int step = kPitchStep[static_cast<std::size_t>(code)] * (1 << duration);
  noisy_ = code == kNoiseCode;
  pitch_.to = static_cast<std::uint16_t>(pitch_.from + step);
  bandwidth_[0].to = kBandwidth[frame_[0] >> 6];
  bandwidth_[1].to = kBandwidth[(frame_[0] >> 4) & 3];
  bandwidth_[2].to = kBandwidth[(frame_[0] >> 2) & 3];
  bandwidth_[3].to = kBandwidth[frame_[0] & 3];
  frequency_[3].to = kFrequency4;
  frequency_[2].to = kFrequency3[frame_[1] >> 5];
  frequency_[1].to = kFrequency2[frame_[1] & 0x1F];
  frequency_[0].to = kFrequency1[frame_[2] >> 3];
  amplitude_.to = kAmplitude[static_cast<std::size_t>(((frame_[2] & 7) << 1) | (frame_[3] >> 7))];
  length_log_ = duration + 9; // 512 samples in 8 ms
  length_ = 1 << length_log_;
  received_ = 0;
}

void Mea8000::stop() {
  state_ = State::Stopped;
  output_ = 0;
}

int Mea8000::sample() {
  if (state_ != State::Started && state_ != State::Slowing) {
    return output_;
  }
  const int part = position_ % kOversampling;
  if (part == 0) {
    last_ = current_;
    current_ = compute();
    output_ = last_;
  } else {
    output_ = last_ + part * (current_ - last_) / kOversampling;
  }
  ++position_;
  if (position_ >= length_) {
    end_frame();
  }
  return output_;
}

void Mea8000::end_frame() {
  shift_frame();
  if (received_ == frame_.size()) {
    decode_frame();
    position_ = 0;
  } else if (repeats_) {
    position_ = 0;
  } else if (state_ == State::Started) {
    amplitude_.to = 0;
    position_ = 0;
    state_ = State::Slowing;
  } else {
    stop();
  }
}

void Mea8000::write_data(std::uint8_t value) {
  if (state_ == State::Stopped) {
    pitch_.to = static_cast<std::uint16_t>(2 * value);
    state_ = State::WaitFirst;
    received_ = 0;
    return;
  }
  if (received_ == frame_.size()) {
    return; // one too many
  }
  frame_[received_] = value;
  ++received_;
  if (received_ == frame_.size() && state_ == State::WaitFirst) {
    // it plays the first frame once, from its loudness down to nothing, before the next one: as MAME has it
    const std::uint16_t first_pitch = pitch_.to;
    pitch_.from = first_pitch;
    decode_frame();
    shift_frame();
    pitch_.from = first_pitch;
    amplitude_.to = 0;
    position_ = 0;
    state_ = State::Started;
  }
}

void Mea8000::write_command(std::uint8_t value) {
  if ((value & kSetRepeat) != 0) {
    repeats_ = (value & kRepeat) != 0;
  }
  if ((value & kStopBit) != 0) {
    stop();
  }
}

void Mea8000::sync_state(emu::StateArchive& archive) {
  archive.section("mea8000", 1, [&] {
    archive.sync("state", state_);
    archive.sync_array("frame", std::span(frame_));
    archive.sync("received", received_);
    archive.sync("repeats", repeats_);
    archive.sync("length", length_);
    archive.sync("length_log", length_log_);
    archive.sync("position", position_);
    archive.sync("last", last_);
    archive.sync("current", current_);
    archive.sync("output", output_);
    archive.sync("phase", phase_);
    const auto sync_glide = [&archive](Glide& glide) {
      archive.sync("from", glide.from);
      archive.sync("to", glide.to);
    };
    for (std::size_t index = 0; index < kFilters; ++index) {
      sync_glide(frequency_[index]);
      sync_glide(bandwidth_[index]);
    }
    archive.sync_array("filtered", std::span(filtered_));
    archive.sync_array("filtered_before", std::span(filtered_before_));
    sync_glide(amplitude_);
    sync_glide(pitch_);
    archive.sync("noisy", noisy_);
  });
}

} // namespace vitrine::devices
