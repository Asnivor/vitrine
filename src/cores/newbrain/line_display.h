// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::newbrain {

// The model AD's display: sixteen characters of fourteen segments, lit one after another by the COP420 through a shift
// register. A character that isn't lit again soon goes dark, as they all do while a tape runs.
class LineDisplay {
public:
  static constexpr int kDigits = 16;
  static constexpr int kDigitDots = 40;
  static constexpr int kWidth = kDigits * kDigitDots;
  static constexpr int kLines = 26;

  LineDisplay();

  void power_on() { digits_.fill(0); }
  // One character's segments, as the shift register has them.
  void light(int digit, std::uint16_t segments, std::int64_t now) {
    const auto index = static_cast<std::size_t>(digit);
    digits_[index] = segments;
    lit_at_[index] = now;
  }
  [[nodiscard]] std::uint16_t digit(int index) const { return digits_[static_cast<std::size_t>(index)]; }

  // Draws it, kWidth dots by kLines, into a picture whose lines are `pitch` dots apart.
  void draw(std::int64_t now, std::uint32_t* out, int pitch) const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kSegments = 14;

  struct Dot {
    int x = 0;
    int y = 0;
  };

  std::array<std::uint16_t, kDigits> digits_{};
  std::array<std::int64_t, kDigits> lit_at_{};
  std::array<std::vector<Dot>, kSegments> shapes_; // the dots of each segment, within a character
};

} // namespace vitrine::cores::newbrain
