// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ngp/kge/ (all of it)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

enum class K1geKind : std::uint8_t {
  K1ge, // eight greys
  K2ge  // 146 of 4096 colours
};

// SNK's K1GE and K2GE, the video chips of the Neo Geo Pocket and the Color: two planes of 32 by 32 characters and 64
// sprites on 160 by 152 dots, with a frame round a window. Its 16K are at 8000h to BFFFh of the machine.
class K1ge {
public:
  static constexpr int kWidth = 160, kHeight = 152;
  static constexpr std::size_t kDots = static_cast<std::size_t>(kWidth) * kHeight;
  static constexpr int kLineClocks = 515;
  static constexpr int kLines = 199; // unless a program changes it
  static constexpr std::size_t kMemory = 0x4000;

  explicit K1ge(K1geKind kind) : kind_(kind) {}

  void power_on();

  // Time goes by. `lines` is told of the two pins, which are low for what they announce, of the start of each line and
  // of each finished picture:
  //   void k1ge_line_blank(bool level);
  //   void k1ge_picture_blank(bool level);
  //   void k1ge_line();
  //   void k1ge_picture();
  template <class Lines>
  void step(int clocks, Lines& lines) {
    clock_ += clocks;
    while (clock_ >= next_) {
      if (next_ == kBlankStart) {
        next_ = kLineClocks;
        if (line_ < kHeight - 1) {
          lines.k1ge_line_blank(!line_blank_wanted());
        }
      } else {
        end_line(lines);
      }
    }
  }

  [[nodiscard]] std::uint8_t read(std::uint32_t address) const;
  // `system` says that the console's own program does it, which alone may choose the older chip's colours.
  void write(std::uint32_t address, std::uint8_t value, bool system);

  // What each dot shows: a grey from 0, the lightest, to 7, or a colour with four bits each of blue, green and red.
  [[nodiscard]] std::span<const std::uint16_t> picture() const { return picture_; }
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] int line() const { return line_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kDotClocks = 3;
  static constexpr int kBlankStart = kWidth * kDotClocks;
  static constexpr std::size_t kSprites = 64;

  struct Tile { // a sprite on the present line
    std::uint8_t x = 0;
    std::uint8_t row = 0;
    std::uint16_t character = 0;
    std::uint8_t priority = 0;
    std::uint8_t colours = 0; // where its colours start
    std::uint8_t palette = 0;
    bool mirrored = false;
  };
  struct Dot {
    std::uint8_t colour = 0; // from the start of those of its kind
    std::uint8_t priority = 0;
    bool there = false;
  };

  [[nodiscard]] bool line_blank_wanted() const { return (memory_[0] & 0x40) != 0; }
  [[nodiscard]] bool picture_blank_wanted() const { return (memory_[0] & 0x80) != 0; }
  template <class Lines>
  void end_line(Lines& lines) {
    draw_to(kWidth);
    clock_ -= kLineClocks;
    next_ = kBlankStart;
    drawn_ = 0;
    ready_ = false;
    lines.k1ge_line_blank(true);
    ++line_;
    if (line_ == kHeight) {
      lines.k1ge_picture_blank(!picture_blank_wanted());
      lines.k1ge_picture();
    }
    if (line_ == last_line()) {
      lines.k1ge_line_blank(!line_blank_wanted());
    } else if (line_ > last_line()) {
      line_ = 0;
      lines.k1ge_picture_blank(true);
    }
    lines.k1ge_line();
  }
  [[nodiscard]] int last_line() const { return memory_[6] > kHeight ? memory_[6] : kHeight; }
  void catch_up();
  void draw_to(int end);
  void look_up_sprites();
  [[nodiscard]] Dot plane_dot(unsigned plane, unsigned x, unsigned y) const;
  [[nodiscard]] Dot sprite_dot(unsigned x) const;
  [[nodiscard]] std::uint8_t character_dot(unsigned character, unsigned row, unsigned column) const;
  [[nodiscard]] std::uint16_t colour(unsigned index) const;
  [[nodiscard]] bool native() const { return kind_ == K1geKind::K2ge && (memory_[kMode] & 0x80) == 0; }

  static constexpr std::size_t kMode = 0x7E2;

  K1geKind kind_;
  std::array<std::uint8_t, kMemory> memory_{};
  int clock_ = 0; // in the line
  int next_ = kBlankStart;
  int line_ = 0;
  int drawn_ = 0;
  bool ready_ = false; // whether the line's sprites have been looked up
  std::array<Tile, kSprites> tiles_{};
  std::size_t tile_count_ = 0;
  std::array<std::uint16_t, kDots> picture_{};
};

} // namespace vitrine::devices
