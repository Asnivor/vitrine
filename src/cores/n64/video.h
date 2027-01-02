// SPDX-License-Identifier: MIT
// Copyright (c) 2020 Themaister
// Derived from: parallel-rdp @ 1cecd042b2619bc505c12bfdc713808386f2b54d parallel-rdp/shaders/vi_{fetch,divot,scale}.frag
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::n64 {

class Video {
public:
  void power(bool pal);
  // The memory that line() reads: where it begins, and how many bytes.
  struct Bytes {
    std::uint32_t from = 0, size = 0;
  };
  static Bytes reads(const std::array<std::uint32_t, 16>& vi);
  void line(const std::array<std::uint32_t, 16>& vi, std::span<const std::uint8_t> memory,
            std::span<const std::uint8_t> hidden);
  emu::VideoView view() const { return {picture_.data(), kWidth, height_, kWidth, kWidth, 480}; }
  void sync_state(emu::StateArchive& archive);

  struct Dot {
    std::array<std::uint8_t, 3> rgb{};
    std::uint8_t coverage = 0;
  };

private:
  static constexpr int kWidth = 640;
  static constexpr int kRows = 288;
  static constexpr int kMargin = 3; // the filters look at so many dots on both sides
  // The widest step is four dots to one of the picture.
  using Dots = std::array<Dot, kWidth * 4 + 2 * kMargin + 8>;
  using Frame = std::array<std::uint32_t, kWidth * kRows * 2>;
  Frame picture_{}, scanning_{};
  void filter(unsigned control, unsigned row, int count);

  // While a line is made only
  std::array<Dots, 4> read_;
  std::array<Dots, 2> filtered_;
  Dots smoothed_;

  int height_ = 240;
  std::uint32_t noise_ = 1;
};

} // namespace vitrine::cores::n64
