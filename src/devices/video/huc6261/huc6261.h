// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Wilbert Pol
// Derived from: MAME @ db241df3f0 src/devices/video/huc6261.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Hudson's HuC6261, the PC-FX's colour encoder: it counts the lines of the television's picture, and puts seven layers
// from four chips over each other. The machine calls begin_line() at the end of each line's sync and draw() with what
// the other chips have for it. See README.md.
class HuC6261 {
public:
  static constexpr int kLineClocks = 1365;
  static constexpr int kSyncStart = kLineClocks - 237;
  static constexpr int kMostLines = 263;
  static constexpr int kFirstLine = 22; // of those with a picture
  static constexpr int kLines = 240;
  // The part of a line that is shown, in clocks.
  static constexpr int kLeft = 80;
  static constexpr int kClocks = 1056;
  static constexpr int kSlowDot = 4, kFastDot = 3;
  // The layers of the HuC6272 and the HuC6271: 256 dots of four clocks each, whatever the HuC6270s' take.
  static constexpr int kPictureWidth = 256;
  static constexpr int kPictureStart = 96, kFastPictureStart = 106;
  // A dot of the HuC6272: its layer from 1 in the upper four bits, and a colour's number, or with kDirect the colour.
  // One of the HuC6271 has no layer.
  static constexpr std::uint32_t kDirect = 1U << 27;

  using PictureLine = std::array<std::uint32_t, kPictureWidth>;
  struct Sources {
    std::span<const std::uint16_t> back, front; // the two HuC6270s, by their dots from the end of the sync
    const PictureLine& king;
    const PictureLine& rainbow;
  };

  void reset();
  [[nodiscard]] std::uint16_t read(int port);
  void write(int port, std::uint16_t value);
  // The same without what reading does.
  [[nodiscard]] std::uint16_t peek(int port) const;

  // Line 0 begins a field.
  void begin_line(int line);
  // Where the beam is, for the status.
  void set_clock(int clock) { clock_ = clock; }
  // A colour of the HuC6271 that its key takes away becomes 0.
  void key(PictureLine& rainbow) const;
  // The line up to clock `to`. `out`: the line's kClocks fast dots, or kClocks / 4 slow ones.
  void draw(int to, const Sources& sources, std::span<std::uint32_t> out);

  [[nodiscard]] int lines() const { return (control_ & 3) == 1 ? kMostLines - 1 : kMostLines; }
  [[nodiscard]] bool fast() const { return (control_ & 8) != 0; }
  [[nodiscard]] int dot_clocks() const { return fast() ? kFastDot : kSlowDot; }
  [[nodiscard]] bool interlaced() const { return (control_ & 2) != 0; }
  [[nodiscard]] bool odd_field() const { return odd_field_; }
  [[nodiscard]] std::span<std::uint16_t> palette() { return palette_; }

  void sync_state(emu::StateArchive& archive);

private:
  // Yuv: Y, U and V in a byte each.
  using Yuv = std::uint32_t;
  enum Layer : std::uint8_t { kKing = 0, kTiles = 4, kSprites, kRainbow, kLayers };

  [[nodiscard]] Yuv colour(unsigned index) const { return widen(palette_[index & 0x1FF]); }
  [[nodiscard]] static Yuv widen(std::uint16_t entry);
  [[nodiscard]] static std::uint32_t rgb(Yuv colour);
  [[nodiscard]] static Yuv blend(std::uint16_t front_parts, Yuv front, std::uint16_t back_parts, Yuv back);
  [[nodiscard]] int cellophane(unsigned layer) const;
  [[nodiscard]] unsigned offset(unsigned layer) const;
  [[nodiscard]] std::uint32_t mix(std::uint16_t back, std::uint16_t front, std::uint32_t king,
                                  std::uint32_t rainbow) const;
  void order_layers();

  std::array<std::uint16_t, 512> palette_{}; // Y of 8 bits, U and V of 4
  std::uint16_t address_ = 0;
  std::uint16_t latch_ = 0;
  std::uint8_t selected_ = 0;
  std::uint16_t control_ = 0, next_control_ = 0;
  std::array<std::uint16_t, 4> offsets_{};
  std::array<std::uint8_t, kLayers> priorities_{};
  std::array<std::uint8_t, kLayers> ranks_{}; // 0: hidden; 1 is the hindmost
  std::array<std::uint16_t, 3> keys_{};
  std::uint16_t cellophane_colour_ = 0;
  std::uint16_t cellophane_control_ = 0;
  std::uint16_t cellophane_sprites_ = 0xFF;
  std::array<std::uint16_t, 6> cellophane_parts_{};
  bool was_interlaced_ = false;
  bool odd_field_ = false;
  int line_ = 0;
  int clock_ = 0;
  int drawn_ = 0; // of the line, in dots of the picture
};

} // namespace vitrine::devices
