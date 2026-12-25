// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::acornsys {

// The System 1's picture: its own front, drawn from photographs of the board. A white panel on the green circuit
// board, with the nine-digit bubble display (its leftmost digit isn't connected) and the keys, which go down as they
// are pressed.
class FrontPanel {
public:
  static constexpr int kWidth = 960;
  static constexpr int kHeight = 720;
  static constexpr int kDigits = 8;
  static constexpr int kSegments = 8;  // a to g, and the point
  using Levels = std::array<std::array<std::uint8_t, kSegments>, kDigits>;

  FrontPanel();

  // Draws the display at these brightnesses (0-255), and the keys that are down (a flag for each of pad_keys()).
  void draw(const Levels& levels, std::span<const bool> held);
  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return picture_; }

private:
  struct Rect {
    int left = 0, top = 0, right = 0, bottom = 0;
  };
  // One pixel that a segment lights: how much of the lit colour it takes.
  struct Lit {
    std::uint32_t at;
    std::uint8_t core;
    std::uint8_t glow;
  };

  void draw_background();
  void draw_key(std::vector<std::uint32_t>& target, std::size_t key, bool down) const;
  void build_segments();
  static Rect key_rect(std::size_t key);

  std::vector<std::uint32_t> base_;     // nothing lit and no key down
  std::vector<std::uint32_t> pressed_;  // every key down
  std::vector<std::uint32_t> picture_;
  std::array<std::array<std::vector<Lit>, kSegments>, kDigits> segments_;
};

} // namespace vitrine::cores::acornsys
