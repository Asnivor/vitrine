// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/next/specnext_sprites.cpp and .h
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::specnext {

// The Next's 128 sprites of 16x16 pixels in 256 colours or 16, on an area of 320x256. A sprite may be placed relative
// to the one before it that isn't ("the anchor"). They are drawn into a line's buffer before the line is shown.
class Sprites {
public:
  static constexpr int kWidth = 320;
  static constexpr int kHeight = 256;
  static constexpr std::uint16_t kOpaque = 0x100; // with the palette's index below it
  using Line = std::array<std::uint16_t, kWidth>;

  void reset();

  // The ports: &303B chooses a sprite and a pattern, &57 takes attributes, &5B takes patterns.
  void select(std::uint8_t value);
  void write_attribute(std::uint8_t value);
  void write_pattern(std::uint8_t value);
  // Reading &303B: bit 0, two sprites touched. It goes with the read.
  [[nodiscard]] std::uint8_t read_status();

  // The registers: &34 the sprite, &35-&39 its attributes, &75-&79 the same and on to the next sprite.
  [[nodiscard]] std::uint8_t mirror_sprite() const { return mirror_sprite_ & 0x7F; }
  void write_mirror_sprite(std::uint8_t value);
  void write_mirror_attribute(int attribute, std::uint8_t value, bool next_sprite);
  // Register &09 bit 4: the ports and the registers point at the same sprite.
  void set_tied(bool on) { tied_ = on; }

  // Draws the sprites that a line crosses. `transparent` is register &4B, `zero_on_top` bit 6 of &15.
  void draw_line(int y, std::uint8_t transparent, bool zero_on_top, Line& line);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kSprites = 128;
  static constexpr std::size_t kAttributes = 8; // five of them used

  struct Placed {
    int x = 0;
    int y = 0;
    int pattern = 0; // in halves of 128 bytes
    int palette_offset = 0;
    int x_scale = 0;
    int y_scale = 0;
    bool sixteen_colours = false;
    bool rotate = false;
    bool mirror_x = false;
    bool mirror_y = false;
    bool unified = false; // an anchor whose relatives turn and grow with it
  };

  void place_all();
  [[nodiscard]] static Placed place(const std::uint8_t* attributes);
  [[nodiscard]] static Placed place_relative(const std::uint8_t* attributes, const Placed& anchor);
  void draw(const Placed& sprite, int row, std::uint8_t transparent, Line& line);
  void tell_mirror();

  std::array<std::uint8_t, 0x4000> patterns_{};
  std::array<std::uint8_t, kSprites * kAttributes> attributes_{};
  std::uint16_t pattern_index_ = 0;
  std::uint16_t attribute_index_ = 0;
  std::uint8_t mirror_sprite_ = 0;
  bool tied_ = false;
  bool collision_ = false;

  // The visible sprites, worked out again when an attribute changes.
  std::array<Placed, kSprites> placed_{};
  std::size_t placed_count_ = 0;
  bool stale_ = true;
};

} // namespace vitrine::cores::specnext
