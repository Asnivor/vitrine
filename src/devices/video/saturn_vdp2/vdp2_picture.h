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

// The picture of the Saturn's VDP2, a line at a time. It only knows what it has been told in `Order`s, one after the
// other, and tells nobody anything: so it may be drawn at once or later, by this thread or another, and is the same.
class SaturnVdp2Picture {
public:
  static constexpr std::size_t kMemory = 0x80000, kColours = 0x1000, kRegisters = 0x90;
  static constexpr int kMostDots = 704, kMostLines = 512;

  struct Order {
    enum class Kind : std::uint8_t {
      Memory,   // `at` in the memory is `value`
      Colour,   // `at` in the colours' memory is `value`
      Register, // number `at` is `value`; `flags`: the colours have another mode
      Colours,  // they have been changed from outside
      Begin,    // the picture begins; `flags`: with the lower field
      Line,     // draw line `at`, for which `value` has the `LineFlags`
    };
    std::uint32_t at = 0;
    std::uint16_t value = 0;
    Kind kind = Kind::Memory;
    std::uint8_t flags = 0;
  };
  enum LineFlags : std::uint16_t {
    kOdd = 1,         // the field
    kShown = 2,       // the picture is on
    kBackBorder = 4,  // the border has the back screen's colour
    kMonitor = 8,     // a mode for monitors of 31 kHz
    kBytes = 16,      // the VDP1's picture has dots of a byte,
    kRotated = 32,    // is turned,
    kHdtv = 64,       // or for such a monitor,
    kSecond = 128,    // and is in its second frame buffer
  };

  SaturnVdp2Picture(const SaturnVdp1& vdp1, std::span<const std::uint8_t> memory, std::span<const std::uint8_t> colours,
                    std::span<const std::uint16_t> registers);

  void execute(const Order& order);
  // As after a reset. `take_all` is needed as well.
  void reset();
  // Everything is new: what it was told before no longer counts.
  void take_all();
  // Whether it keeps its own copy of the memory and registers, which only orders change, for drawing later than told.
  void keep_copies(bool own);
  // Clears the picture when it gets another size.
  void set_size(int dots, int lines, bool clear);
  void clear();

  [[nodiscard]] std::span<const std::uint32_t> pixels() const { return pixels_; }
  void sync_state(emu::StateArchive& archive);
  void sync_pixels(emu::StateArchive& archive) { archive.sync_array("pixels", std::span(pixels_)); }

private:
  static constexpr unsigned kPlanes = 5; // the turned one, then the four scrolled ones: the first of these may turn too
  static constexpr unsigned kLayers = 7; // the sprites, the planes, and the back screen
  static constexpr unsigned kSprites = 0, kBack = 6;
  using Dots = std::array<std::uint32_t, kMostDots>;
  template <class T>
  using Row = std::array<T, kMostDots>;

  enum class Format : std::uint8_t { Colours16, Colours256, Colours2048, Rgb555, Rgb888 };

  // The VDP1's picture in this line.
  struct Sprites {
    std::span<const std::uint8_t> frame;
    bool has_bytes, is_rotated, is_hdtv;
    [[nodiscard]] std::span<const std::uint8_t> shown() const { return frame; }
    [[nodiscard]] bool bytes() const { return has_bytes; }
    [[nodiscard]] bool rotated() const { return is_rotated; }
    [[nodiscard]] bool hdtv() const { return is_hdtv; }
  };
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
  [[nodiscard]] bool interlaced() const { return (registers_[0] & 0xC0) != 0; }

  void begin_picture(bool lower);
  void draw_line();
  [[nodiscard]] std::uint16_t colour_word(std::size_t place) const {
    return static_cast<std::uint16_t>(colours_[place] << 8 | colours_[place + 1]);
  }
  // With colours of 24 bits, the two halves of each lie in different halves of the memory.
  [[nodiscard]] std::uint16_t read_colour(std::uint32_t offset) const {
    offset &= kColours - 2;
    return colour_word(colour_mode() < 2 ? offset : (offset & 2) << 10 | (offset >> 1 & 0x7FE));
  }
  void ready_colour(std::size_t place);
  [[nodiscard]] std::uint32_t colour_at(std::uint32_t index) const { return ready_colours_[index & 0x7FF]; }
  void make_colours();

  // A line.
  void find_accesses();
  void find_cell_scroll();
  void read_planes();
  [[nodiscard]] bool plane_on(unsigned plane) const;
  void scroll_line(unsigned plane);
  void turn_line();
  [[nodiscard]] bool has_coefficient(unsigned which, std::uint32_t at) const;
  template <bool kColours, bool kWords, bool kCentre>
  [[nodiscard]] Coefficient coefficient(std::uint32_t at) const;
  using ReadCoefficient = Coefficient (SaturnVdp2Picture::*)(std::uint32_t) const;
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
  // What a dot of the frame buffer comes to. Without `coloured` it has no colour or ratio.
  struct SpriteDot {
    std::uint32_t colour;
    std::uint8_t priority, ratio;
    bool coloured, calculates, shade, shadow, clear;
  };
  [[nodiscard]] SpriteDot sprite_dot(const SpriteRules& rules, std::uint16_t data, std::uint8_t byte) const;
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

  const SaturnVdp1& vdp1_;
  // The chip's own, and the copies.
  const std::span<const std::uint8_t> true_memory_, true_colours_;
  const std::span<const std::uint16_t> true_registers_;
  std::vector<std::uint8_t> own_memory_;
  std::array<std::uint8_t, kColours> own_colours_{};
  std::array<std::uint16_t, kRegisters> own_registers_{};
  bool copies_ = false;
  // Those that it draws from.
  const std::uint8_t* memory_;
  const std::uint8_t* colours_;
  const std::uint16_t* registers_;
  int dots_ = 0, lines_ = 0;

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
  bool odd_ = false, shown_ = false, back_border_ = false, monitor_ = false;
  Sprites sprites_{};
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
