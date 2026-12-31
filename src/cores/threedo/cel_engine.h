// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/3do_madam.{h,cpp} (the registers, the packed form, left and right form,
// where a list is broken off), license BSD-3-Clause, copyright-holders Angelo Salese
//
// Written from 3DO's own descriptions, US 5,596,693 and US 5,572,235 (the control block, the data's forms, the pixel
// processor) and WO 94/10644 (the corners and the fill).

#pragma once

#include "cores/threedo/memory.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::threedo {

// Madam's cel engine: it walks a list of control blocks in memory, and draws each one's picture turned, scaled and bent
// into any shape with four corners, blended with what is there. See docs/threedo.md.
class CelEngine {
public:
  struct Point {
    std::int32_t x = 0;
    std::int32_t y = 0;
    friend bool operator==(const Point&, const Point&) = default;
  };
  using Corners = std::array<Point, 4>; // clockwise, of a pixel that isn't turned over

  // Registers.
  std::uint32_t control = 0;    // SCOBCTL0
  std::uint32_t ppmpc = 0;      // the pixel processor's two control halves
  std::uint32_t pitches = 0;    // REGCTL0
  std::uint32_t clip = 0;       // REGCTL1: the last row and column
  std::uint32_t read_base = 0;  // REGCTL2
  std::uint32_t write_base = 0; // REGCTL3

  void reset();
  void start(std::uint32_t list) {
    next_ = list;
    running_ = true;
  }
  void stop() { running_ = false; }
  [[nodiscard]] bool running() const { return running_; }

  // Draws one cel, and gives the ticks of 12.5 MHz that it had the memory for.
  int run_cel(Memory& memory);

  [[nodiscard]] std::uint16_t palette(unsigned index) const { return palette_[index & 31]; }
  void set_palette(unsigned index, std::uint16_t value) { palette_[index & 31] = value; }

  // One row of what a four-cornered shape covers: the columns from `left` to before `right`.
  struct Span {
    std::int32_t y;
    std::int32_t left;
    std::int32_t right;
    bool clockwise;
  };
  // Calls paint(span) for each row from `top` to `bottom` that has something; paint returns false to stop.
  template <class Paint>
  static void fill(const Corners& corners, std::int32_t top, std::int32_t bottom, Paint&& paint);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kTransparent = 1U << 31;
  static constexpr int kMostPixels = 2048;

  class Bits;
  // A colour of the pixel processor, before its bits 15 and 0 are chosen.
  struct Mixer;

  [[nodiscard]] std::uint32_t decode(std::uint32_t pixel) const;
  int unpack_row(Memory& memory, std::uint32_t row, int pixels);
  int unpack_packed_row(Memory& memory, std::uint32_t& row);
  void load_palette(Memory& memory, std::uint32_t from);
  bool draw_row(Memory& memory, int pixels, std::int64_t x, std::int64_t y, std::int64_t dx, std::int64_t dy);
  // The dots of a row from `from` until before `to`, all from one pixel of the source.
  void put(Memory& memory, std::int32_t from, std::int32_t to, std::int32_t y, std::uint32_t source, bool vertical,
           bool horizontal);

  std::uint32_t next_ = 0;
  bool running_ = false;
  std::int32_t x_ = 0, y_ = 0;             // 16.16
  std::int32_t dx_ = 0, dy_ = 0;           // 12.20, from a pixel to the next
  std::int32_t line_dx_ = 0, line_dy_ = 0; // 16.16, from a row to the next
  std::int32_t ddx_ = 0, ddy_ = 0;         // 12.20, added to the first two after each row
  std::uint32_t first_preamble_ = 0;
  std::uint32_t second_preamble_ = 0;
  std::array<std::uint16_t, 32> palette_{};

  // Of the cel in work.
  std::uint32_t flags_ = 0;
  bool first_pixel_ = false;
  std::int64_t painted_ = 0;
  std::array<std::uint32_t, kMostPixels> pixels_{};
};

template <class Paint>
void CelEngine::fill(const Corners& corners, std::int32_t top, std::int32_t bottom, Paint&& paint) {
  // A side of the shape: from the topmost corner down one way round.
  struct Side {
    const Corners& corners;
    unsigned step;
    unsigned at;
    int edges = 0;

    // Its X in a row, by a line that begins at minus the height and adds the width; false below its end.
    bool find(std::int32_t y, std::int32_t& x) {
      for (; edges < 3; ++edges, at = (at + step) & 3) {
        const Point& from = corners[at];
        const Point& to = corners[(at + step) & 3];
        if (y < from.y || y >= to.y)
          continue;
        const std::int64_t height = std::int64_t{to.y} - from.y;
        const std::int64_t width = std::int64_t{to.x} - from.x;
        const std::int64_t moved = (width < 0 ? -width : width) * (y - from.y) / height;
        x = static_cast<std::int32_t>(from.x + (width < 0 ? -moved : moved));
        return true;
      }
      return false;
    }
  };

  unsigned highest = 0;
  std::int32_t lowest = corners[0].y;
  for (unsigned i = 1; i < 4; ++i) {
    if (corners[i].y < corners[highest].y)
      highest = i;
    if (corners[i].y > lowest)
      lowest = corners[i].y;
  }
  Side left{corners, 3, highest};
  Side right{corners, 1, highest};
  const std::int32_t first = corners[highest].y > top ? corners[highest].y : top;
  for (std::int32_t y = first; y < lowest && y <= bottom; ++y) {
    std::int32_t a = 0;
    std::int32_t b = 0;
    if (!left.find(y, a) || !right.find(y, b))
      return;
    if (a == b)
      continue;
    if (!paint(a < b ? Span{y, a, b, true} : Span{y, b, a, false}))
      return;
  }
}

} // namespace vitrine::cores::threedo
