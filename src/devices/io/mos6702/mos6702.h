// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/machine/mos6702.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// MOS Technology's 6702 (README.md): the SuperPET's key to its languages. Each of its eight data lines has a shift
// register that goes round; a line whose level has changed turns over the bit that comes out, and that turns a bit of
// the answer.
class Mos6702 {
public:
  Mos6702() { reset(); }

  void reset() {
    for (std::size_t i = 0; i < kLeftmost.size(); ++i) {
      shift_[i] = (((kFirst | 1) >> i) & 1) != 0 ? kLeftmost[i] : std::uint8_t{0};
    }
    value_ = kFirst;
    last_odd_ = 1;
    wants_odd_ = false;
  }

  [[nodiscard]] std::uint8_t read() const { return value_; }

  // Even and odd values take turns; one out of turn is not heard.
  void write(std::uint8_t data) {
    if (((data & 1) != 0) != wants_odd_) {
      return;
    }
    if (wants_odd_) {
      const int changed = last_odd_ ^ data;
      for (std::size_t i = 0; i < kLeftmost.size(); ++i) {
        int shift = shift_[i];
        if (((changed >> i) & 1) != 0) {
          shift ^= kLeftmost[i];
        }
        if ((shift & 1) != 0) {
          value_ = static_cast<std::uint8_t>(value_ ^ (1 << i));
          shift |= kLeftmost[i] << 1;
        }
        shift_[i] = static_cast<std::uint8_t>(shift >> 1);
      }
      last_odd_ = data;
    }
    wants_odd_ = !wants_odd_;
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("Mos6702", 1, [&] {
      ar.sync_array("Shift", std::span(shift_));
      ar.sync("Value", value_);
      ar.sync("LastOdd", last_odd_);
      ar.sync("WantsOdd", wants_odd_);
    });
  }

private:
  static constexpr std::uint8_t kFirst = 0xD6;
  static constexpr std::array<std::uint8_t, 8> kLeftmost{1 << 5, 1 << 2, 1 << 6, 1 << 7,
                                                         1 << 0, 1 << 2, 1 << 4, 1 << 1};

  std::array<std::uint8_t, 8> shift_{};
  std::uint8_t value_ = kFirst;
  std::uint8_t last_odd_ = 1;
  bool wants_odd_ = false;
};

} // namespace vitrine::devices
