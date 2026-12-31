// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/vdp/{vdp.cpp,renderer/vdp_renderer_sw.cpp},
// include/ymir/hw/vdp/{vdp2_regs.hpp,vdp2_defs.hpp,vdp_state.hpp}
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/saturn_vdp1/vdp1.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The Saturn's VDP2: four scrolled planes and two turned ones, from its own 512K, over each other and the VDP1's
// picture, with 4K of colours. It also makes the picture's timing, and tells the VDP1 and the console of it.
class SaturnVdp2 {
public:
  static constexpr std::size_t kMemory = 0x80000, kColours = 0x1000;
  static constexpr int kMostDots = 704, kMostLines = 512;

  // What the console does as the picture goes on.
  class Console {
  public:
    virtual void hblank(bool in_vblank, std::int64_t now) = 0;
    virtual void vblank(bool begins, std::int64_t now) = 0;
    // About a millisecond before the picture's end, when the pads are read.
    virtual void before_vblank(std::int64_t now) = 0;

  protected:
    ~Console() = default;
  };

  SaturnVdp2(Console& console, SaturnVdp1& sprites, bool pal);
  void power_on(std::int64_t now);
  void reset(std::int64_t now);

  [[nodiscard]] std::uint16_t read_memory(std::uint32_t offset) const { return word(offset); }
  void write_memory(std::uint32_t offset, std::uint16_t value, std::uint16_t mask);
  [[nodiscard]] std::uint16_t read_colour(std::uint32_t offset) const;
  void write_colour(std::uint32_t offset, std::uint16_t value, std::uint16_t mask);
  [[nodiscard]] std::uint16_t read(std::uint32_t offset, std::int64_t now);
  void write(std::uint32_t offset, std::uint16_t value, std::uint16_t mask);
  // A light gun saw the beam there, in dots and lines of the picture.
  void latch(unsigned x, unsigned y);

  // In clocks of the processors, whose rate goes with the picture's width.
  void run_to(std::int64_t now) {
    while (next_ <= now)
      step();
  }
  [[nodiscard]] std::int64_t next_event() const { return next_; }
  // The line's clocks were counted at another rate until now.
  void move_time(std::int64_t change) { next_ += change; }

  // The picture so far, in ARGB. `finished` counts the pictures.
  [[nodiscard]] std::span<const std::uint32_t> pixels() const { return pixels_; }
  [[nodiscard]] int dots() const { return dots_; }
  [[nodiscard]] int lines() const { return lines_; }
  [[nodiscard]] unsigned finished() const { return finished_; }
  [[nodiscard]] bool interlaced() const { return (registers_[0] & 0xC0) != 0; }
  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] bool in_hblank() const { return hblank_; }
  [[nodiscard]] bool in_vblank() const { return vblank_; }

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] std::span<std::uint8_t> colours() { return colours_; }
  void colours_changed() { colours_stale_ = true; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr unsigned kPlanes = 5; // the turned one, then the four scrolled ones: the first of these may turn too
  static constexpr unsigned kLayers = 7; // the sprites, the planes, and the back screen
  static constexpr unsigned kSprites = 0, kBack = 6;
  using Dots = std::array<std::uint32_t, kMostDots>;
  template <class T>
  using Row = std::array<T, kMostDots>;

  enum class Format : std::uint8_t { Colours16, Colours256, Colours2048, Rgb555, Rgb888 };
  enum class Part : std::uint8_t { Picture, RightBorder, LeftBorder };
  enum class Phase : std::uint8_t { Picture, BottomBorder, Blank, Skip, TopBorder, LastLine };

  // Two windows and that of the sprites, as one of the users of windows has them.
  struct Windows {
    std::uint8_t bits; // of its byte in the registers
    bool sprites;      // whether it has the third
  };
  struct Plane {
    bool on, bitmap, big_cells, two_words, extended, line_colour, clear, calculates, shadowed, mosaic;
    Format format;
    std::uint8_t priority, priority_mode, calculation_mode, codes, ratio;
    std::uint16_t supplement; // for patterns of one word
    // For bitmaps.
    std::uint32_t width, height, bitmap_palette;
    bool bitmap_calculates, bitmap_priority;
    std::uint32_t colours; // where its own begin
    Windows windows;
    // Which banks of memory it may read, and how late what it reads comes.
    std::array<bool, 4> reads_names, reads_dots, late;
    std::array<std::uint32_t, 4> ahead;
  };
  struct Scrolled {
    std::uint32_t x, y, step; // 11.8 bits
    std::uint32_t table;
    std::uint32_t cell_scroll; // of the column before
    std::uint8_t mosaic_line;
  };
  // What a layer has fetched last.
  struct Fetch {
    std::uint32_t current, next; // patterns
    std::uint32_t index, cell, address, from;
    bool readable;
  };
  struct Turned {
    std::int32_t x, y;
    std::uint32_t coefficient;
  };
  struct TurnedLine {
    std::array<std::int32_t, 352> x, y, sprite_x, sprite_y;
    std::array<bool, 352> clear;
    std::array<std::uint32_t, 352> line_colour;
  };
  struct Layer {
    Dots colour;
    Row<std::uint8_t> priority;
    Row<bool> calculates;
  };
  struct Dot {
    std::uint32_t colour;
    std::uint8_t priority;
    bool calculates;
  };
  struct Coefficient {
    std::int32_t value;
    std::uint8_t line_colour;
    bool clear;
  };

  [[nodiscard]] std::uint16_t reg(unsigned offset) const { return registers_[offset / 2]; }
  [[nodiscard]] unsigned bits(unsigned offset, unsigned from, unsigned count) const {
    return static_cast<unsigned>(reg(offset)) >> from & ((1U << count) - 1);
  }
  [[nodiscard]] bool bit(unsigned offset, unsigned at) const { return (reg(offset) >> at & 1) != 0; }
  // Of a pair of registers: bits 16 to 18 are the high one's.
  [[nodiscard]] std::uint32_t table_address(unsigned offset) const {
    return static_cast<std::uint32_t>(reg(offset) & 7) << 17 | static_cast<std::uint32_t>(reg(offset + 2)) << 1;
  }
  [[nodiscard]] std::uint16_t word(std::uint32_t offset) const {
    offset &= kMemory - 2;
    return static_cast<std::uint16_t>(memory_[offset] << 8 | memory_[offset + 1]);
  }
  [[nodiscard]] std::uint32_t long_word(std::uint32_t offset) const {
    return static_cast<std::uint32_t>(word(offset & ~3U)) << 16 | word(offset | 2);
  }
  [[nodiscard]] bool wide() const { return dots_ > 352; }
  [[nodiscard]] bool double_density() const { return bits(0x00, 6, 2) == 3; }
  [[nodiscard]] unsigned colour_mode() const { return bits(0x0E, 12, 2); }
  [[nodiscard]] SaturnVdp1::Screen screen() const;

  // Timing.
  void step();
  void next_line();
  void begin_phase();
  void set_mode();

  // The colours.
  [[nodiscard]] std::size_t colour_place(std::uint32_t offset) const;
  [[nodiscard]] std::uint32_t colour_at(std::uint32_t index) const { return ready_colours_[index & 0x7FF]; }
  void make_colours();

  // A line.
  void draw_line();
  void find_accesses();
  void find_cell_scroll();
  void read_planes();
  [[nodiscard]] bool plane_on(unsigned plane) const;
  void begin_picture();
  void scroll_line(unsigned plane);
  void turn_line();
  [[nodiscard]] bool has_coefficient(unsigned which, std::uint32_t at) const;
  template <bool kColours, bool kWords, bool kCentre>
  [[nodiscard]] Coefficient coefficient(std::uint32_t at) const;
  using ReadCoefficient = Coefficient (SaturnVdp2::*)(std::uint32_t) const;
  [[nodiscard]] ReadCoefficient coefficient_reader(unsigned which) const;
  void window(Windows windows, Row<bool>& inside) const;
  void draw_sprites();
  // What the registers say about the sprites' dots, for one line.
  struct SpriteRules {
    unsigned type;
    bool windows, own_colours, bytes, as_window, window_shade;
    std::uint32_t colours;
    std::array<std::uint8_t, 8> priorities, ratios;
  };
  void draw_sprite_dot(const SpriteRules& rules, unsigned x, std::uint32_t place, const Row<bool>& window);
  template <Format kFormat>
  void draw_scrolled(unsigned plane);
  template <Format kFormat>
  void draw_turned(unsigned plane);
  void draw_plane(unsigned plane, bool turned);
  [[nodiscard]] std::uint32_t one_word_pattern(const Plane& plane, std::uint16_t data) const;
  [[nodiscard]] unsigned find_cell(const Plane& plane, Fetch& fetch, std::uint32_t x, std::uint32_t y,
                                   const std::array<std::uint32_t, 16>& pages, unsigned plane_shift,
                                   unsigned size) const;
  template <Format kFormat>
  [[nodiscard]] Dot cell_dot(const Plane& plane, Fetch& fetch, std::uint32_t x, std::uint32_t y,
                             const std::array<std::uint32_t, 16>& pages, unsigned plane_shift, unsigned size) const;
  template <Format kFormat>
  [[nodiscard]] Dot pattern_dot(const Plane& plane, Fetch& fetch, std::uint32_t x, std::uint32_t y,
                                unsigned cell) const;
  // Where the dots of a pattern's or a bitmap's row are, and what they have in common. Dot `x` is at `at + (x ^ flip)`.
  struct Source {
    std::uint32_t base, at, flip, palette;
    bool calculates, priority, bitmap;
  };
  template <Format kFormat>
  [[nodiscard]] Source pattern_source(const Plane& plane, std::uint32_t pattern, std::uint32_t y, unsigned cell) const;
  template <Format kFormat>
  void draw_run(const Plane& plane, Fetch& fetch, const Source& source, unsigned from, unsigned count, Layer& layer,
                std::size_t to) const;
  template <Format kFormat>
  [[nodiscard]] Dot bitmap_dot(const Plane& plane, Fetch& fetch, std::uint32_t base, std::uint32_t x,
                               std::uint32_t y) const;
  template <Format kFormat>
  [[nodiscard]] Dot dot(const Plane& plane, Fetch& fetch, std::uint32_t base, std::uint32_t at, std::uint32_t palette,
                        bool calculates, bool priority, bool bitmap) const;
  [[nodiscard]] unsigned turned_by(unsigned x) const;
  void turned_line_colour(unsigned plane, unsigned x, unsigned by);
  void compose();

  Console& console_;
  SaturnVdp1& sprites_;
  const bool pal_;

  std::vector<std::uint8_t> memory_ = std::vector<std::uint8_t>(kMemory);
  std::array<std::uint8_t, kColours> colours_{};
  std::array<std::uint16_t, 0x90> registers_{};

  // The beam.
  std::int64_t next_ = 0;
  Part part_ = Part::Picture;
  Phase phase_ = Phase::Picture;
  int line_ = 0;
  bool odd_ = true, second_field_ = false, hblank_ = false, vblank_ = false, latched_ = false;
  bool shown_ = false, back_border_ = false; // as they were at the picture's top
  std::uint8_t mode_ = 0; // the bits of the first register that the timing goes by, as they are taken
  std::uint16_t beam_x_ = 0, beam_y_ = 0x3FF, line_skip_ = 0;
  int dots_ = 320, lines_ = 224;
  unsigned finished_ = 0;

  // The planes as they move down the picture.
  std::array<Scrolled, 4> scrolled_{};
  std::array<Turned, 2> turned_{};
  std::array<Fetch, 6> fetches_{}; // the scrolled planes', then those of the turned ones

  // Made from the registers and memory again when they have changed.
  bool colours_stale_ = true, accesses_stale_ = true;
  std::array<std::uint32_t, 0x800> ready_colours_{};
  std::array<std::array<bool, 4>, kPlanes> names_{}, dots_read_{}, late_{};
  std::array<std::array<std::uint32_t, 4>, kPlanes> ahead_{};
  std::uint32_t cell_scroll_step_ = 0;
  std::array<std::uint32_t, 2> cell_scroll_first_{};
  std::array<bool, 2> cell_scroll_late_{}, cell_scroll_twice_{};

  // The line being drawn.
  int y_ = 0;
  std::array<Plane, kPlanes> planes_{};
  std::array<std::array<std::uint32_t, 16>, 4> pages_{};
  std::array<std::array<std::array<std::uint32_t, 16>, 2>, 2> turned_pages_{}; // of each turn, for either plane
  std::array<TurnedLine, 2> turned_lines_{};
  std::array<Layer, kLayers - 1> layers_{};
  Row<bool> sprite_shade_{}, sprite_shadow_{}, sprite_window_{}; // the attribute's bit, a shadow's pattern
  Row<bool> sprite_clear_{};
  Row<std::uint8_t> sprite_ratio_{};
  std::array<Dots, 2> turned_colours_{}; // the line colours of the turned planes
  Row<bool> turned_window_{};
  std::uint32_t line_colour_ = 0, back_colour_ = 0;

  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(std::size_t{kMostDots} * kMostLines);
};

} // namespace vitrine::devices
