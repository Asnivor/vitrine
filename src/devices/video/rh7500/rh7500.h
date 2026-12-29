// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) PSI, kasami, partlyhuman and the contributors of LoopyMSE and Gloopy
// Derived from: Gloopy @ a87f853d21 src/video/{video,render}.cpp and vdp_local.h
// Modifications: Copyright (C) 2026 Vitrine contributors

// The video chip of Casio's Loopy: four bitmaps, two tile maps and 128 objects on two screens, which it puts together
// in one of six ways. See README.md.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

namespace vitrine::devices {

class Rh7500 {
public:
  static constexpr int kWidth = 256;
  static constexpr int kWideWidth = 512;
  static constexpr int kMostLines = 240;
  static constexpr int kLines = 263;
  static constexpr int kClocks = 1365;                 // of its own in a line
  static constexpr std::int64_t kFrameClocks = 267970; // of the processor, 263 lines
  // How far into the picture's pause a frame of ours begins. It is outside the picture with 224 and with 240 lines.
  static constexpr int kPauseLines = 16;

  // A colour of 15 bits, red the highest, as 0xFFRRGGBB
  [[nodiscard]] static constexpr std::uint32_t shown_color(std::uint32_t color) {
    constexpr std::uint32_t kSolid = 0xFF000000;
    const auto channel = [color](int shift) {
      const std::uint32_t value = color >> shift & 31;
      return value << 3 | value >> 2;
    };
    return kSolid | channel(10) << 16 | channel(5) << 8 | channel(0);
  }

  // Times are the processor's clocks.
  void reset(std::int64_t time);

  // `offset` is from 04000000h, even, up to 60FFFh. 5Dxxxh is the board's, and shares only the last value.
  [[nodiscard]] std::uint16_t read(std::uint32_t offset, std::int64_t time);
  void write(std::uint32_t offset, std::uint16_t value, std::int64_t time);
  // Registers keep the half that isn't written.
  void write_byte(std::uint32_t offset, std::uint8_t value, std::int64_t time);
  // What it has read last stays on its bus, and an address without anything gives that.
  [[nodiscard]] std::uint16_t last_read() const { return last_read_; }
  void keep_read(std::uint16_t value) { last_read_ = value; }
  // Of a word, for the processor. Its DMA writes tiles in two more.
  [[nodiscard]] int access_clocks(std::uint32_t offset, bool writes, std::int64_t time) const;

  // What came at a time. The processor takes the first three as pulses.
  struct Events {
    bool pause = false;     // the picture's end, NMI
    bool compared = false;  // IRQ0
    bool third = false;     // IRQ2, for a line that has been captured
    bool converted = false; // the board's analogue value is there
  };
  Events run_to(std::int64_t time);
  [[nodiscard]] std::int64_t due() const;
  // Whether a converted value makes IRQ2
  [[nodiscard]] bool conversion_interrupts() const { return third_enabled() && (compare_[0] & 0x10) != 0; }
  // The pin that asks for DMA
  [[nodiscard]] bool raster_low() const { return raster_low_; }
  [[nodiscard]] bool scans_pad() const { return (mode_ & 0x10) != 0; }
  [[nodiscard]] bool scans_mouse() const { return (mode_ & 0x08) != 0; }

  // ---- the picture ----
  [[nodiscard]] int visible_lines() const { return (mode_ & 2) != 0 ? kMostLines : kMostLines - 16; }
  // At a frame's end: 256 or 512 pixels wide
  void finish_picture();
  [[nodiscard]] bool wide() const { return wide_; }
  [[nodiscard]] std::span<const std::uint32_t> pixels() const { return shown_; }

  [[nodiscard]] std::span<std::uint8_t> bitmap() { return bitmap_; }
  [[nodiscard]] std::span<std::uint8_t> tiles() { return tiles_; }
  [[nodiscard]] std::span<std::uint8_t> objects() { return objects_; }
  [[nodiscard]] std::span<std::uint8_t> palette() { return palette_; }
  [[nodiscard]] std::span<const std::uint8_t> bitmap() const { return bitmap_; }
  [[nodiscard]] std::span<const std::uint8_t> tiles() const { return tiles_; }
  [[nodiscard]] std::span<const std::uint8_t> objects() const { return objects_; }
  [[nodiscard]] std::span<const std::uint8_t> palette() const { return palette_; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
  static constexpr int kFirstCount = -84; // of HCOUNT, at a line's boundary
  static constexpr int kLastCount = 257;
  static constexpr int kColors = 256;
  static constexpr int kBitmaps = 4;
  static constexpr std::size_t kMostSplits = 16;
  static constexpr std::size_t kMostColorSplits = 8;

  using Colors = std::array<std::uint16_t, kColors>;
  using Row = std::array<std::uint8_t, kWidth>;
  struct Split {
    std::int32_t x = 0;
    std::uint16_t value = 0;
  };
  // The colours up to a place in the line, before a register or the palette was written
  struct ColorSplit {
    std::int32_t end = 0;
    std::array<std::uint16_t, 2> backdrops{};
    Colors palette{};
  };
  // What a screen's pixels stand for
  struct Shade {
    Colors a{};
    Colors b{};
  };
  struct MapPlace {
    int columns;
    int rows;
    std::uint32_t second; // the other layer's map
    std::uint32_t characters;
  };

  // ---- time ----
  [[nodiscard]] std::int64_t clocks_to(int count) const {
    return (std::int64_t{count - kFirstCount} * 4 * line_clocks_ + kClocks - 1) / kClocks; // where the count has come
  }
  [[nodiscard]] int count_at(std::int64_t time) const {
    return kFirstCount + static_cast<int>((time - line_start_) * kClocks / (4 * std::int64_t{line_clocks_}));
  }
  [[nodiscard]] std::uint16_t column(std::int64_t time) const;
  [[nodiscard]] std::uint16_t row(std::int64_t time) const;
  [[nodiscard]] bool in_picture() const { return line_ >= 0 && line_ < visible_lines(); }
  [[nodiscard]] bool before(int count, std::int64_t time) const { return !in_picture() || count_at(time) < count; }
  [[nodiscard]] int bitmap_wait(std::int64_t time) const;
  void begin_line(std::int64_t time);
  void end_line(Events& events);
  void plan_compare(std::int64_t time);
  void set_raster();
  [[nodiscard]] bool third_enabled() const { return (compare_[0] & 0x49) == 0x49; }

  // ---- registers ----
  [[nodiscard]] std::uint16_t* find(std::uint32_t offset);
  [[nodiscard]] static std::uint16_t kept_bits(std::uint32_t offset);
  void write_control(std::uint32_t offset, std::uint16_t value, std::int64_t time);
  void split_colors(int quarters, std::int64_t time);
  void fill_row(std::uint32_t offset);

  // ---- drawing ----
  [[nodiscard]] std::uint16_t layers() const { return display_[1]; }
  [[nodiscard]] MapPlace map_place() const;
  [[nodiscard]] std::uint8_t tile_pixel(std::uint32_t start, std::uint32_t place, bool deep, std::uint8_t bank) const;
  void draw_line();
  void draw_map(std::size_t index);
  void draw_bitmap(std::size_t index);
  void draw_objects(unsigned layer);
  void compose(int from, int to);
  [[nodiscard]] Shade shade() const;
  [[nodiscard]] static std::uint16_t mix(std::uint16_t a, std::uint16_t b, bool less, bool half);
  void capture(int from, int to, std::span<const std::uint16_t, kWidth> mixed);

  std::array<std::uint8_t, 0x20000> bitmap_{};
  std::array<std::uint8_t, 0x10000> tiles_{};
  std::array<std::uint8_t, 0x200> objects_{};
  std::array<std::uint8_t, 0x200> palette_{};
  std::array<std::uint8_t, 0x200> captured_{};
  Colors colors_{}; // the palette as numbers

  std::uint16_t mode_ = 0;
  std::uint16_t raster_ = 0;
  std::array<std::uint16_t, 0x30> bitmaps_{}; // 59000h: four of each, eight bytes apart
  std::array<std::uint16_t, 0x12> maps_{};    // 5A000h, the objects' too
  std::array<std::uint16_t, 6> display_{};    // 5B000h
  std::array<std::uint16_t, 3> compare_{};    // 5C000h
  std::array<std::uint16_t, 3> fill_{};       // 5E000h
  std::uint16_t last_read_ = 0;

  // ---- the line ----
  std::int64_t line_start_ = 0;
  std::int32_t line_clocks_ = 1019;
  std::int32_t line_rest_ = 0;
  std::int32_t line_ = 0; // negative before the picture
  std::int64_t compare_at_ = kNever;
  std::int64_t rise_at_ = kNever;
  std::int64_t fall_at_ = kNever;
  std::int64_t switch_at_ = kNever;
  std::int64_t convert_at_ = kNever;
  bool fallen_ = false;
  bool raster_low_ = false;
  bool captures_ = false;

  // What the picture takes at set times
  std::array<std::uint16_t, kBitmaps> line_x_{};
  std::array<std::uint16_t, kBitmaps> frame_y_{};
  std::array<std::uint16_t, kBitmaps> frame_place_{};
  std::uint8_t frame_shown_ = 0; // a bit for each bitmap
  std::array<std::uint8_t, kBitmaps> kept_color_{};
  std::array<std::uint16_t, 2> map_x_{};
  std::array<std::uint16_t, 2> map_y_{}; // at the line's start
  std::uint8_t maps_shown_ = 0;
  std::array<std::uint32_t, 2> split_count_{};
  std::array<std::array<Split, kMostSplits>, 2> splits_{};
  std::uint32_t color_split_count_ = 0;
  std::array<ColorSplit, kMostColorSplits> color_splits_{};

  // ---- output only ----
  std::array<Row, 2> screens_{}; // A and B
  bool wide_drawn_ = false;
  bool wide_ = false;
  std::array<std::uint32_t, static_cast<std::size_t>(kWideWidth) * kMostLines> drawn_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kWideWidth) * kMostLines> shown_{};
};

} // namespace vitrine::devices
