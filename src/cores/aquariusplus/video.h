// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2024 Frank van den Hoef
// Derived from: aquarius-plus @ d6e72df81b System/emulator/fpga_cores/aqplus/AqpVideo.cpp and
//               System/fpga_cores/aqplus/src/video/*.v
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::aquariusplus {

// The Aquarius+'s picture: the Aquarius's text in 40 or 80 columns, over or under a tile map or a bitmap, with 64
// sprites. Every line is sent twice, as VGA needs. Times are lines from the frame's start and dots into them.
class Video {
public:
  static constexpr int kDotsPerLine = 910;
  static constexpr int kLines = 525;
  static constexpr int kVisibleWidth = 704;
  static constexpr int kVisibleLines = 240; // of two lines each

  Video();

  void power_on();
  void reset();

  // The beam gets to one of the 525 lines.
  void start_line(int line);
  // Draws what the beam has passed, before something changes that shows at once.
  void draw_to(int dot);

  // Registers E0 to EF, by their last digit.
  [[nodiscard]] std::uint8_t read(int index) const;
  void write(int index, std::uint8_t value);
  [[nodiscard]] bool interrupt() const { return (status_ & mask_) != 0; }
  [[nodiscard]] bool in_picture() const; // for port FD

  // The text and colour RAM as the CPU has it, from 0 to 7FF.
  [[nodiscard]] std::uint8_t read_text(std::size_t address) const { return text_[text_place(address)]; }
  void write_text(std::size_t address, std::uint8_t value) { text_[text_place(address)] = value; }

  [[nodiscard]] std::span<std::uint8_t> text() { return text_; }
  [[nodiscard]] std::span<std::uint8_t> characters() { return characters_; }
  [[nodiscard]] std::span<std::uint8_t> vram() { return vram_; }
  [[nodiscard]] std::span<const std::uint8_t> characters() const { return characters_; }
  [[nodiscard]] std::span<const std::uint8_t> vram() const { return vram_; }
  [[nodiscard]] const std::uint32_t* pixels() const { return picture_.data(); }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kBorder = 32; // dots at each side
  static constexpr int kFirstActive = 16;
  static constexpr int kActiveLines = 200;
  static constexpr std::size_t kLineBuffer = 512;

  struct Sprite {
    std::uint16_t x = 0;
    std::uint8_t y = 0;
    std::uint16_t tile = 0;
    std::uint8_t attributes = 0;
  };

  [[nodiscard]] std::size_t text_place(std::size_t address) const;
  void draw_graphics(int line);
  void draw_tiles(int line);
  void draw_sprites(int line);
  void put_tile(std::size_t x, std::size_t pattern, bool flipped, std::uint8_t attributes, bool sprite);
  void set_colour(std::size_t index);

  std::array<std::uint8_t, 0x1000> text_{}; // 2K of characters, then 2K of their colours
  std::array<std::uint8_t, 0x800> characters_{};
  std::array<std::uint8_t, 0x4000> vram_{};
  std::array<std::uint16_t, 64> palette_{};
  std::array<Sprite, 64> sprites_{};

  std::uint8_t control_ = 0;
  std::uint16_t scroll_x_ = 0;
  std::uint8_t scroll_y_ = 0;
  std::uint8_t sprite_select_ = 0;
  std::uint8_t palette_select_ = 0;
  std::uint8_t interrupt_line_ = 0;
  std::uint8_t mask_ = 0;
  std::uint8_t status_ = 0;
  bool wide_ = false; // 80 columns, as of the last vertical blank

  int line_ = 0;  // of the 525
  int drawn_ = 0; // dots of it
  bool line_matched_ = false;
  std::array<std::uint8_t, kLineBuffer> graphics_{}; // the line now sent
  std::array<std::uint8_t, kLineBuffer> next_{};     // and the one being made

  std::array<std::uint32_t, 64> colours_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kVisibleWidth) * kVisibleLines> picture_{};
};

} // namespace vitrine::cores::aquariusplus
