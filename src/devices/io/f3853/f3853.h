// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Juergen Buchmueller, Wilbert Pol, hap
// Derived from: MAME @ db241df3f0 src/devices/machine/f3853.cpp, f3853.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   The 3853 alone, driven by the time of its timer's next event instead of MAME's timers.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Fairchild's 3853 static memory interface: for an F8, the addresses of its memory (which the F8 class keeps itself), a
// timer, and an interrupt with a vector in two registers. Times are in the CPU's clock.
class F3853 {
public:
  void reset() {
    vector_ = 0;
    external_ = false;
    timed_ = false;
    request_ = false;
    due_ = kNever;
  }

  // The four ports: the vector's high and low bytes, the interrupt control and the timer. The last two can't be read.
  [[nodiscard]] std::uint8_t read(int port) const {
    return static_cast<std::uint8_t>((port & 3) == 0 ? vector_ >> 8 : (port & 3) == 1 ? vector_ : 0);
  }
  void write(int port, std::uint8_t value, std::int64_t now) {
    run_to(now);
    switch (port & 3) {
    case 0:
      vector_ = static_cast<std::uint16_t>((vector_ & 0x00FF) | (value << 8));
      break;
    case 1:
      vector_ = static_cast<std::uint16_t>((vector_ & 0xFF00) | value);
      break;
    case 2:
      external_ = (value & 3) == 1;
      timed_ = (value & 3) == 3;
      break;
    default:
      request_ = false;
      due_ = value == kStopped ? kNever : now + std::int64_t{kPrescaler} * counts_left(value);
      break;
    }
  }

  // The external line; true is its active, low level.
  void set_external(bool active) {
    if (active && !line_ && external_) {
      request_ = true;
    }
    line_ = active;
  }

  void run_to(std::int64_t now) {
    while (due_ <= now) {
      request_ = request_ || timed_;
      due_ += std::int64_t{kPrescaler} * kPeriod;
    }
  }

  [[nodiscard]] bool interrupt() const { return request_; }
  // Bit 7 of the vector says which: clear for the timer, set for the external line.
  std::uint16_t acknowledge() {
    request_ = false;
    return static_cast<std::uint16_t>(external_ ? vector_ | 0x0080 : vector_ & 0xFF7F);
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("F3853", 1, [&] {
      archive.sync("vector", vector_);
      archive.sync("external", external_);
      archive.sync("timed", timed_);
      archive.sync("request", request_);
      archive.sync("line", line_);
      archive.sync("due", due_);
    });
  }

  // The timer is a shift register with feedback, not a counter: the steps from `value` to FEh, where it interrupts.
  [[nodiscard]] static int counts_left(std::uint8_t value) { return kCounts[value]; }

private:
  static constexpr int kPrescaler = 31;
  static constexpr int kPeriod = 255;
  static constexpr std::uint8_t kStopped = 0xFF;
  static constexpr std::int64_t kNever = INT64_MAX;

  static constexpr std::array<std::uint8_t, 256> kCounts = [] {
    std::array<std::uint8_t, 256> counts{};
    counts[kStopped] = 0xFF;
    int value = 0xFE;
    for (int count = 0xFE; count >= 0; --count) {
      counts[static_cast<std::size_t>(value)] = static_cast<std::uint8_t>(count);
      const int feedback = ((value >> 7) ^ (value >> 5) ^ (value >> 4) ^ (value >> 3) ^ 1) & 1;
      value = ((value << 1) | feedback) & 0xFF;
    }
    return counts;
  }();

  std::uint16_t vector_ = 0;
  bool external_ = false;
  bool timed_ = false;
  bool request_ = false;
  bool line_ = false;
  std::int64_t due_ = kNever;
};

} // namespace vitrine::devices
