// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Grgo Ružičanin and funacan contributors
// Derived from: Funacan @ 7517ca0727 src/video/ppu.{h,cpp}
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// UMC's UM6618, the picture of Funtech's Super A'Can: four tilemaps, a fifth layer that turns and zooms, 128 sprites
// that zoom, two windows, and a mixer that adds the numbers of colours. 256 or 320 dots by 224 or 240 lines, 256
// colours. A line is drawn at once, with what the registers and the memory hold at its start.
class Um6618 {
public:
  static constexpr int kMaxWidth = 320;
  static constexpr int kMaxHeight = 240;
  static constexpr std::size_t kRegisters = 256; // words, as all of these
  static constexpr std::size_t kColors = 256;
  static constexpr std::size_t kMemoryWords = 0x10000;

  // Registers that others look at, by their words.
  enum Register : unsigned {
    kStatus = 0x00,
    kLine = 0x01,
    kColumn = 0x02,
    kMode = 0x04,
    kRasterOn = 0x05,  // bit 15, and the line at which level 5 is asked for
    kRasterOff = 0x06, // and the one at which that ends
    kTransfer = 0x08,  // eight, of the transfers that this chip's memory gets
  };

  void power_on();
  // The beam comes to `line`, from 0 to 261; those of the picture are drawn.
  void begin_line(int line);

  // `clocks` are the oscillator's since the line began.
  [[nodiscard]] std::uint16_t read(unsigned index, int clocks) const;
  void write(unsigned index, std::uint16_t value) { registers_[index % kRegisters] = value; }
  [[nodiscard]] std::uint16_t peek(unsigned index) const { return registers_[index % kRegisters]; }
  [[nodiscard]] std::span<std::uint16_t, kColors> colors() { return colors_; }
  [[nodiscard]] std::uint16_t color(unsigned index) const { return colors_[index % kColors]; }
  [[nodiscard]] std::span<std::uint16_t, kMemoryWords> memory() { return memory_; }
  [[nodiscard]] std::span<const std::uint16_t, kMemoryWords> memory() const { return memory_; }

  // The frame being shown.
  [[nodiscard]] int width() const { return wide_ ? kMaxWidth : kNarrow; }
  [[nodiscard]] int height() const { return low_ ? kLow : kMaxHeight; }
  [[nodiscard]] const std::uint32_t* pixels() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kNarrow = 256;
  static constexpr int kLow = 224;
  static constexpr int kTilemaps = 4;
  static constexpr int kTurned = 4; // the fifth layer
  static constexpr int kLayers = 5;
  static constexpr int kWindows = 2;
  static constexpr int kMixed = kLayers + kWindows;

  struct Dot {
    std::uint8_t color = 0;
    bool solid = false;
    bool covers = false; // it goes before a sprite of the same priority
  };
  using Line = std::array<Dot, kMaxWidth>;
  struct SpriteDot {
    std::uint8_t color = 0;
    std::uint8_t priority = 0;
    std::uint8_t under = 0; // the sprite below a mixing one
    bool mixes = false;
    bool masked = false;
  };
  // What a line's layer or window is for all of its dots.
  struct Layer {
    bool shown = false;
    bool adds = false;
    int priority = 0;
  };

  [[nodiscard]] bool wide_line() const { return (registers_[kMode] & 0x0100) != 0; }
  [[nodiscard]] int line_width() const { return wide_line() ? kMaxWidth : kNarrow; }
  [[nodiscard]] std::uint16_t word(std::uint32_t at) const { return memory_[at % kMemoryWords]; }
  [[nodiscard]] std::uint8_t byte(std::uint32_t at) const;
  [[nodiscard]] unsigned tile_dot(int bits, std::uint32_t tile, int x, int y) const;

  void begin_picture();
  void step_turned(int line);
  void draw_tilemap(int which, int line);
  void draw_turned(int line);
  void draw_sprites(int line);
  void draw_sprite(std::uint32_t entry, int line);
  void draw_window(int which, int line);
  void mix(std::uint32_t* out) const;

  std::array<std::uint16_t, kRegisters> registers_{};
  std::array<std::uint16_t, kColors> colors_{};
  std::array<std::uint16_t, kMemoryWords> memory_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kMaxWidth) * kMaxHeight> pixels_{};

  int line_ = 0;
  bool odd_frame_ = false;
  bool wide_ = false;
  bool low_ = false;
  // How far the fifth layer has gone down the lines, and what of that a mosaic shows.
  std::int32_t turned_origin_ = 0;
  std::array<std::int32_t, 2> turned_{};
  std::array<std::int32_t, 2> turned_shown_{};
  // Whether the last frame, and this one so far, had a sprite that only masks.
  bool had_mask_ = false;
  bool has_mask_ = false;

  std::array<Line, kMixed> lines_{};
  std::array<Layer, kMixed> layers_{};
  std::array<SpriteDot, kMaxWidth> sprites_{};
};

} // namespace vitrine::devices
