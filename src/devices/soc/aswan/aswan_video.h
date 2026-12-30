// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Sour
// Derived from: Mesen2 @ b9fa69ddc6 Core/WS/WsPpu.{h,cpp}
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Whose chip it is: ASWAN is in the WonderSwan, SPHINX in the WonderSwan Color, SPHINX2 in the SwanCrystal.
enum class AswanKind : std::uint8_t { Aswan, Sphinx, Sphinx2 };

// The chip's picture: two layers of tiles and 128 sprites, 224 dots by 144 in 256 clocks by 159 lines. A line is
// put together at the end of the one before, and its dots get their colours one a clock.
class AswanVideo {
public:
  static constexpr int kWidth = 224;
  static constexpr int kHeight = 144;
  static constexpr int kLineClocks = 256;
  static constexpr int kLines = 159; // as nearly every program leaves it
  static constexpr std::size_t kDots = static_cast<std::size_t>(kWidth) * kHeight;
  static constexpr std::uint16_t kWhite = 0x0FFF;

  // What has just happened: the line's dots are out, or another line has begun.
  enum class Event : std::uint8_t { None, Blank, Line };

  // `ram` is the chip's 64K, of which the first kind has 16K.
  AswanVideo(AswanKind kind, std::span<const std::uint8_t> ram) : ram_(ram), kind_(kind) {}

  void power_on();
  // As the console's own program leaves it.
  void skip_boot();

  Event clock();
  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] int dot() const { return dot_; }
  [[nodiscard]] bool at_marked_line() const { return line_ == marked_line_; }
  // Whether a picture has been finished since the last call.
  bool take_shown();
  // Four bits each of red, green and blue.
  [[nodiscard]] std::span<const std::uint16_t, kDots> picture() const { return shown_; }

  // Ports 00-3F, and 70-77 of the last kind, but for 1A.
  [[nodiscard]] std::uint8_t read(unsigned port, bool colour) const;
  void write(unsigned port, std::uint8_t value);
  // Port 60, from the next picture on.
  void set_mode(std::uint8_t mode);
  void sleep(bool on) { asleep_ = on; }
  [[nodiscard]] bool asleep() const { return asleep_; }
  // The panel gets nothing any more.
  void switch_off() { off_ = true; }
  // The segments beside the picture: asleep, upright, level, and three for the program.
  [[nodiscard]] std::uint8_t segments() const { return segments_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Mode : std::uint8_t { Grey, TwoBits, FourBits, Packed };
  enum Shown : std::uint8_t {
    kBack = 0x01,
    kFront = 0x02,
    kSprites = 0x04,
    kSpriteWindow = 0x08,
    kOutside = 0x10,
    kFrontWindow = 0x20
  };
  struct Layer {
    std::uint16_t map = 0;
    std::uint8_t x = 0;
    std::uint8_t y = 0;
  };
  struct Window {
    std::uint8_t left = 0;
    std::uint8_t top = 0;
    std::uint8_t right = 0;
    std::uint8_t bottom = 0;
    [[nodiscard]] bool holds(int x, int y) const { return x >= left && x <= right && y >= top && y <= bottom; }
  };
  // What a line takes over when it begins.
  struct Lines {
    std::uint8_t control = 0;
    std::array<Layer, 2> layers{};
    Window front;
    Window sprites;
  };
  struct Dot {
    std::uint8_t palette = 0;
    std::uint8_t colour = 0;
    std::uint8_t priority = 0;
  };
  static constexpr std::size_t kPens = 64;

  [[nodiscard]] unsigned address_mask() const { return kind_ == AswanKind::Aswan ? 0x3FFF : 0x7FFF; }
  [[nodiscard]] std::uint8_t ram(std::size_t address) const { return ram_[address & ram_mask_]; }
  [[nodiscard]] bool four_bits() const { return mode_ >= Mode::FourBits; }
  // Whether a dot of this colour is seen: in the modes of two bits, half of the palettes have no hole.
  [[nodiscard]] bool solid(unsigned palette, unsigned colour) const {
    return colour != 0 || (!four_bits() && (palette & 4) == 0);
  }
  [[nodiscard]] unsigned pixel(unsigned row, unsigned column) const;
  [[nodiscard]] std::uint16_t colour_of(const Dot& dot) const;
  [[nodiscard]] std::uint16_t grey(unsigned shade) const;
  void copy_sprites();
  void draw_line();
  void draw_sprites(std::array<Dot, kWidth>& row) const;
  void draw_layer(std::size_t index, std::array<Dot, kWidth>& row) const;
  void end_line();
  void show();
  static void sync_lines(emu::StateArchive& archive, Lines& lines);

  std::span<const std::uint8_t> ram_;
  std::size_t ram_mask_ = 0xFFFF;
  AswanKind kind_;

  int dot_ = 0;
  int line_ = 0;
  Mode mode_ = Mode::Grey;
  Mode next_mode_ = Mode::Grey;
  Lines set_;     // the registers
  Lines latched_; // and what this line has of them
  std::uint8_t backdrop_ = 0;
  std::uint8_t marked_line_ = 0;
  std::uint8_t sprite_table_ = 0;
  std::uint8_t first_sprite_ = 0;
  std::uint8_t sprite_count_ = 0;
  std::uint8_t sprites_now_ = 0;
  std::uint8_t maps_ = 0;
  std::uint8_t panel_ = 0;
  std::uint8_t segments_ = 0;
  std::uint8_t last_line_ = kLines - 1;
  std::uint8_t porch_ = 0;
  bool asleep_ = false;
  bool off_ = false;
  std::array<std::uint8_t, 8> shades_{};
  std::array<std::uint8_t, kPens> pens_{};
  std::array<std::uint8_t, 8> crystal_{}; // the last kind's settings of its panel
  std::array<std::uint8_t, 512> sprites_{};
  std::array<std::array<Dot, kWidth>, 2> rows_{};

  std::array<std::uint16_t, kDots> drawn_{};
  std::array<std::uint16_t, kDots> shown_{};
  bool finished_ = false;
};

} // namespace vitrine::devices
