// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/saa5050/saa5050.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::poly1 {

// The Poly's picture: two pages of teletext and two of graphics, one over another or mixed, on a dim background.
class Picture {
public:
  static constexpr int kLineCycles = 64;
  static constexpr int kLines = 314;
  // What the monitor shows, at 12 MHz and with each line twice.
  static constexpr int kWidth = 624;
  static constexpr int kVisibleLines = 288;
  static constexpr int kHeight = kVisibleLines * 2;

  // The memory it is made from and the video port's two outputs.
  struct Source {
    std::span<const std::uint8_t> text;             // two pages, 1K each
    std::span<const std::uint8_t> graphics;         // the first page
    std::span<const std::uint8_t> second_graphics;
    std::uint8_t port_a = 0;
    std::uint8_t port_b = 0;
  };

  void start_field();
  // The frame's lines come in order.
  void draw_line(int line, const Source& source);

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kDots = 480;
  static constexpr int kColumns = 40;
  using Colours = std::array<std::uint8_t, kDots>; // of a line: bit 0 red, 1 green, 2 blue

  // One page's teletext generator, which finds its double-height rows itself.
  struct Text {
    devices::Saa5050 chip;
    bool lower_half = false; // this row is the lower half of the one above

    void draw(std::span<const std::uint8_t> page, int line, std::array<Colours, 2>& out);
  };

  std::array<Text, 2> text_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kWidth) * kHeight> pixels_{};
};

} // namespace vitrine::cores::poly1
