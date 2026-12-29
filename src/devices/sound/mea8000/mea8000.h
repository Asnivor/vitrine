// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Antoine Mine
// Copyright (C) Antoine Mine' 2006
// Derived from: MAME @ db241df3f0 src/devices/sound/mea8000.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// The Philips MEA 8000, a speech synthesiser of 1983: a sawtooth or noise through four filters, whose frequencies and
// widths come from the computer in frames of four bytes, 8 to 64 ms of speech each. It has no words of its own.
//
// The machine runs it: a sample() every kClockDivider clocks of the chip.
class Mea8000 {
public:
  static constexpr int kClockDivider = 60; // 64 kHz at its 3.84 MHz

  Mea8000();

  void reset();

  // The status: bit 7 is set while a byte is accepted.
  [[nodiscard]] std::uint8_t status() const { return accepts_byte() ? 0x80 : 0x00; }
  // The first byte after a stop is the pitch; then come the frames.
  void write_data(std::uint8_t value);
  // Bit 4 stops the speech; bit 2, if bit 3 is set, says whether the last frame repeats when no other has come.
  void write_command(std::uint8_t value);

  // The next output sample, -32767 to 32767.
  int sample();

  void sync_state(emu::StateArchive& archive);

private:
  enum class State : std::uint8_t {
    Stopped,
    WaitFirst, // it has the pitch, not yet a whole frame
    Started,
    Slowing, // the last frame again, fading, as no other came
  };
  static constexpr std::size_t kFilters = 4;
  static constexpr int kTableSize = 3600;
  static constexpr int kNoiseSize = 8192;

  // A value that glides from one frame's to the next's.
  struct Glide {
    std::uint16_t from = 0;
    std::uint16_t to = 0;
  };

  [[nodiscard]] bool accepts_byte() const {
    return state_ == State::Stopped || state_ == State::WaitFirst ||
           (state_ == State::Started && received_ < frame_.size());
  }
  [[nodiscard]] int now(const Glide& glide) const {
    return glide.from + (((glide.to - glide.from) * position_) >> length_log_);
  }
  [[nodiscard]] int filter(std::size_t index, int input);
  [[nodiscard]] int noise();
  [[nodiscard]] int sawtooth();
  [[nodiscard]] int compute();
  void shift_frame();
  void decode_frame();
  void end_frame();
  void stop();

  std::array<std::int32_t, kTableSize> cosine_{};      // a filter's frequency to its coefficient
  std::array<std::int32_t, kTableSize> width_{};       // and its bandwidth to the other two
  std::array<std::int32_t, kTableSize> width_twice_{};
  std::array<std::int16_t, kNoiseSize> noise_{};

  State state_ = State::Stopped;
  std::array<std::uint8_t, 4> frame_{};
  std::uint8_t received_ = 0; // bytes of it
  bool repeats_ = false;
  std::int32_t length_ = 0; // of the frame, in samples
  std::int32_t length_log_ = 0;
  std::int32_t position_ = 0;
  std::int32_t last_ = 0; // the samples are computed at 8 kHz, and joined by lines
  std::int32_t current_ = 0;
  std::int32_t output_ = 0;
  std::uint32_t phase_ = 0;
  std::array<Glide, kFilters> frequency_{};
  std::array<Glide, kFilters> bandwidth_{};
  std::array<std::int32_t, kFilters> filtered_{};
  std::array<std::int32_t, kFilters> filtered_before_{};
  Glide amplitude_; // in thousandths
  Glide pitch_;     // in Hz
  bool noisy_ = false;
};

} // namespace vitrine::devices
