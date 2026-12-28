// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/sprinter.cpp (the Covox Blaster's register, rates and buffer)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/sprinter/covox_blaster.h"

#include <span>
#include <utility>

namespace vitrine::cores::sprinter {
namespace {

// Ticks to a sample, less one, by the control register's low four bits. 0: it stands still.
constexpr std::array<std::uint8_t, 16> kDividers{13, 9, 0, 0, 0, 0, 0, 0, 27, 19, 13, 9, 6, 4, 3, 1};
constexpr int kMiddle = 0x8000;

} // namespace

void CovoxBlaster::reset() {
  control_ = 0;
  writing_ = 0;
  next_sample_ = INT64_MAX;
}

std::int64_t CovoxBlaster::period() const {
  const int divider = kDividers[control_ & 0x0F];
  return buffered() && divider != 0 ? std::int64_t{kTickClocks} * (divider + 1) : 0;
}

void CovoxBlaster::write_control(std::uint8_t value, std::int64_t clock) {
  control_ = value;
  reading_ = 0;
  writing_ = 0;
  low_half_next_ = sixteen_bit();
  next_sample_ = period() != 0 ? clock + period() : INT64_MAX;
}

void CovoxBlaster::write_data(std::uint8_t value, devices::StereoSynth& synth, std::uint32_t time) {
  const auto sample = static_cast<std::uint16_t>(value << 8);
  if (buffered()) {
    buffer_[writing_] = sample;
    ++writing_;
  } else {
    set_output(sample, sample, synth, time);
  }
}

void CovoxBlaster::write_buffer(std::uint8_t value) {
  if (!sixteen_bit()) {
    buffer_[writing_] = static_cast<std::uint16_t>(value << 8);
    ++writing_;
    return;
  }
  if (low_half_next_) {
    buffer_[writing_] = value;
  } else {
    buffer_[writing_] = static_cast<std::uint16_t>(buffer_[writing_] | (value ^ 0x80) << 8); // signed samples
    ++writing_;
  }
  low_half_next_ = !low_half_next_;
}

bool CovoxBlaster::half() const {
  return ((interrupts() ? reading_ ^ writing_ : reading_) & 0x80) != 0;
}

bool CovoxBlaster::play(devices::StereoSynth& synth, std::uint32_t time) {
  next_sample_ += period();
  std::uint16_t left = buffer_[reading_];
  ++reading_;
  std::uint16_t right = left;
  if (stereo()) {
    right = buffer_[reading_];
    ++reading_;
  }
  if (sixteen_bit()) {
    std::swap(left, right);
  }
  set_output(left, right, synth, time);
  if (!interrupts() || (reading_ & 0x7F) != 0) {
    return false;
  }
  writing_ = reading_ ^ 0x80;
  return true;
}

void CovoxBlaster::set_output(std::uint16_t left, std::uint16_t right, devices::StereoSynth& synth,
                              std::uint32_t time) {
  const std::array<int, 2> levels{(left - kMiddle) * full_ / kMiddle, (right - kMiddle) * full_ / kMiddle};
  synth.add_delta(time, levels[0] - output_[0], levels[1] - output_[1]);
  output_ = levels;
}

void CovoxBlaster::sync_state(emu::StateArchive& archive) {
  archive.section("covox_blaster", 1, [&] {
    archive.sync("control", control_);
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("reading", reading_);
    archive.sync("writing", writing_);
    archive.sync("low_half_next", low_half_next_);
    archive.sync("next_sample", next_sample_);
    archive.sync_array("output", std::span(output_));
  });
}

} // namespace vitrine::cores::sprinter
