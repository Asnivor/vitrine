// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Wilbert Pol, hap
// Derived from: MAME @ db241df3f0 src/devices/video/hlcd0488.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew: the lines are set together,
// and the outputs are read instead of sent.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Hughes' HLCD 0488, a driver for a liquid crystal display of sixteen rows by sixteen columns: eight latches of four
// bits that are filled one after the other, and eight more that drive the glass.
class Hlcd0488 {
public:
  // The four data lines and the two that say what happens with them. While the clock is low, the latch that the
  // counter points at takes the data; when it rises, the counter goes on. The pulse sets the counter back, and with
  // the clock high the latches go to the glass.
  void set(std::uint8_t data, bool pulse, bool clock) {
    if (pulse) {
      count_ = 0;
    }
    if (!clock) {
      latches_[count_] = static_cast<std::uint8_t>(data & 0x0F);
    } else if (!clock_ && !pulse) {
      count_ = static_cast<std::uint8_t>((count_ + 1) % kLatches);
    }
    if (pulse && clock) {
      shown_ = latches_;
    }
    clock_ = clock;
  }
  void power_on() {
    latches_ = shown_ = {};
    count_ = 0;
    clock_ = false;
  }

  // The outputs, the first in bit 15.
  [[nodiscard]] std::uint16_t rows() const { return half(0); }
  [[nodiscard]] std::uint16_t columns() const { return half(kLatches / 2); }

  void sync_state(emu::StateArchive& archive) {
    archive.section("HLCD0488", 1, [&] {
      archive.sync_array("latches", std::span(latches_));
      archive.sync_array("shown", std::span(shown_));
      archive.sync("count", count_);
      archive.sync("clock", clock_);
    });
    count_ %= kLatches;
  }

private:
  static constexpr std::uint8_t kLatches = 8;

  [[nodiscard]] std::uint16_t half(std::size_t first) const {
    unsigned outputs = 0;
    for (std::size_t index = 0; index < kLatches / 2; ++index) {
      outputs = outputs << 4 | shown_[first + index];
    }
    return static_cast<std::uint16_t>(outputs);
  }

  std::array<std::uint8_t, kLatches> latches_{};
  std::array<std::uint8_t, kLatches> shown_{};
  std::uint8_t count_ = 0;
  bool clock_ = false;
};

} // namespace vitrine::devices
