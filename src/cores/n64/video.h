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
  void line(const std::array<std::uint32_t, 16>& vi, std::span<const std::uint8_t> memory,
            std::span<const std::uint8_t> hidden);
  emu::VideoView view() const { return {picture_.data(), kWidth, height_, kWidth, kWidth, 480}; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kWidth = 640;
  static constexpr int kRows = 288;
  using Frame = std::array<std::uint32_t, kWidth * kRows * 2>;
  Frame picture_{}, scanning_{};
  int height_ = 240;
  std::uint32_t noise_ = 1;
};

} // namespace vitrine::cores::n64
