// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Wilbert Pol, Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pcfx.cpp, src/devices/machine/pcfx_intc.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::pcfx {

inline constexpr std::int64_t kNever = INT64_MAX;

// Who asks for the processor, and with which of its levels 8 to 15 each does.
class InterruptControl {
public:
  // As the bits of its registers have them.
  enum Source : std::uint8_t { kSecondTiles = 0x02, kKing = 0x04, kFirstTiles = 0x08, kPads = 0x10, kTimer = 0x40 };

  void reset() {
    mask_ = kAll;
    levels_.fill(0);
  }
  [[nodiscard]] std::uint16_t read(unsigned index, unsigned asking) const {
    switch (index) {
    case 0:
      return static_cast<std::uint16_t>(asking);
    case 1:
      return mask_;
    case 2:
      return static_cast<std::uint16_t>(levels_[0] | levels_[1] << 3 | levels_[2] << 6 | levels_[3] << 9);
    default:
      return static_cast<std::uint16_t>(levels_[4] | levels_[5] << 3 | levels_[6] << 6);
    }
  }
  void write(unsigned index, std::uint16_t value) {
    if (index == 1) {
      mask_ = value & kAll;
    } else if (index >= 2 && mask_ == kAll) { // they only change while nobody is let through
      const std::size_t first = index == 2 ? 0 : 4;
      const std::size_t count = index == 2 ? 4 : 3;
      for (std::size_t source = 0; source < count; ++source) {
        levels_[first + source] = value >> (source * 3) & 7;
      }
    }
  }
  // The highest of those that ask, or -1.
  [[nodiscard]] int level(unsigned asking) const {
    constexpr int kFirst = 8;
    int highest = -1;
    for (std::size_t source = 0; source < levels_.size(); ++source) {
      if ((asking & ~unsigned{mask_} & 1U << source) != 0) {
        highest = std::max(highest, kFirst + levels_[source]);
      }
    }
    return highest;
  }
  void sync_state(emu::StateArchive& archive) {
    archive.section("interrupts", 1, [&] {
      archive.sync("mask", mask_);
      archive.sync_array("levels", std::span(levels_));
    });
  }

private:
  static constexpr std::uint8_t kAll = 0x7F;
  std::uint8_t mask_ = kAll;
  std::array<std::uint8_t, 7> levels_{};
};

// Counts down, a step in 15 clocks, and begins again.
class Timer {
public:
  void reset() {
    control_ = 0;
    period_ = counter_ = 0xFFFF;
    due_ = kNever;
  }
  [[nodiscard]] std::uint16_t control() const { return control_; }
  [[nodiscard]] std::uint16_t period() const { return period_; }
  [[nodiscard]] std::uint16_t counter(std::int64_t now) const {
    return (control_ & kRuns) == 0 ? counter_ : static_cast<std::uint16_t>((due_ - now + kStep - 1) / kStep & 0xFFFF);
  }
  void write_control(std::uint16_t value, std::int64_t now) {
    if ((control_ & kRuns) == 0 && (value & kRuns) != 0) {
      due_ = now + length();
    } else if ((control_ & kRuns) != 0 && (value & kRuns) == 0) {
      counter_ = counter(now);
      due_ = kNever;
    }
    control_ = value & 7;
  }
  void write_period(std::uint16_t value) { period_ = value; }
  [[nodiscard]] std::int64_t next_event() const { return due_; }
  void run_to(std::int64_t now) {
    while (now >= due_) {
      due_ += length();
      control_ |= kAsks;
    }
  }
  [[nodiscard]] bool interrupt() const { return control_ == (kAsks | kRuns | kLets); }

  void sync_state(emu::StateArchive& archive) {
    archive.section("timer", 1, [&] {
      archive.sync("control", control_);
      archive.sync("period", period_);
      archive.sync("counter", counter_);
      archive.sync("due", due_);
    });
  }

private:
  static constexpr std::uint16_t kLets = 1, kRuns = 2, kAsks = 4;
  static constexpr int kStep = 15;
  [[nodiscard]] std::int64_t length() const { return std::int64_t{period_ != 0 ? period_ : 0x10000} * kStep; }

  std::uint16_t control_ = 0;
  std::uint16_t period_ = 0xFFFF;
  std::uint16_t counter_ = 0xFFFF;
  std::int64_t due_ = kNever;
};

// A socket for a pad: 32 bits come in when the program asks for them.
class PadPort {
public:
  void reset() {
    control_ = kReceives | kClearsTap;
    done_ = false;
    data_ = 0;
    due_ = kNever;
  }
  [[nodiscard]] std::uint16_t status() const { return static_cast<std::uint16_t>(control_ | (done_ ? kDone : 0)); }
  [[nodiscard]] std::uint16_t data(bool upper) const { return static_cast<std::uint16_t>(data_ >> (upper ? 16 : 0)); }
  void taken() { done_ = false; }
  // Whether a transfer begins.
  bool write_control(std::uint16_t value, std::int64_t now) {
    if ((control_ & kStarts) != 0 || done_) {
      return false;
    }
    control_ = value & 7;
    if ((control_ & kStarts) == 0) {
      return false;
    }
    due_ = now + kTransfer;
    return true;
  }
  [[nodiscard]] std::int64_t next_event() const { return due_; }
  void finish(std::uint32_t data) {
    data_ = data;
    done_ = true;
    control_ &= static_cast<std::uint8_t>(~kStarts);
    due_ = kNever;
  }
  [[nodiscard]] bool interrupt() const { return done_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("pad", 1, [&] {
      archive.sync("control", control_);
      archive.sync("done", done_);
      archive.sync("data", data_);
      archive.sync("due", due_);
    });
  }

private:
  static constexpr std::uint8_t kStarts = 1, kClearsTap = 2, kReceives = 4, kDone = 8;
  static constexpr int kTransfer = 1536; // clocks, as Mednafen has it; MAME has 100 microseconds

  std::uint8_t control_ = kReceives | kClearsTap;
  bool done_ = false;
  std::uint32_t data_ = 0;
  std::int64_t due_ = kNever;
};

} // namespace vitrine::cores::pcfx
