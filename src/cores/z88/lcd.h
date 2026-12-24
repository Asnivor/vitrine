// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/z88/blink.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::z88 {

// The physical memory as Blink reaches it: where each of the 256 banks' 16K are, or null where nothing answers.
inline constexpr std::size_t kBankSize = 16 * 1024;
using BankMap = std::array<const std::uint8_t*, 256>;

// The LCD (an Optrex DMF690N, 640x64 dots with a second, grey level) as Blink draws it every 10 ms from its screen
// file: eight rows of characters six or eight dots wide, two bytes each, until the row is full.
class Lcd {
public:
  static constexpr int kWidth = 640;
  static constexpr int kHeight = 64;
  static constexpr int kMargin = 8; // the glass round the dots
  static constexpr int kFullWidth = kWidth + 2 * kMargin;
  static constexpr int kFullHeight = kHeight + 2 * kMargin;

  Lcd();

  void draw(const Blink& blink, const BankMap& banks);
  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

private:
  void draw_row(int row, const Blink::ScreenFiles& files, bool flash, const BankMap& banks);

  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::cores::z88
