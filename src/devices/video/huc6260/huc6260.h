// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// PC Engine colour encoder. The host supplies palette indices from the VDC and
// schedules a line every 1365 master clocks. Each output sample spans one master
// clock, so changing CR between lines never requires rescaling earlier lines.
class HuC6260 {
public:
  static constexpr int kLineClocks = 1365;
  static constexpr int kWidth = 1128;
  static constexpr int kHeight = 242;

  int divider() const {
    constexpr int kDividers[] = {4, 3, 2, 2};
    return kDividers[control_ & 3];
  }
  int lines() const { return 262 + ((control_ >> 2) & 1); }
  std::uint8_t read(int port);
  void write(int port, std::uint8_t data);
  std::uint32_t colour(int index) const;
  void render(std::span<const std::uint16_t> dots, std::span<std::uint32_t> output) const;

  std::array<std::uint16_t, 512> palette_{};
  std::uint16_t address_ = 0;
  std::uint8_t control_ = 0;
};
} // namespace vitrine::devices
