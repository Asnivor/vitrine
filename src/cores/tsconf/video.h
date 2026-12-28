// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/evo/tsconf_m.cpp (the modes, the layers and where the registers count from)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::tsconf {

using Registers = std::array<std::uint8_t, 256>;

// The picture's registers. The others are the machine's: tsconf.cpp.
enum VideoReg : std::uint8_t {
  kVConfig = 0x00,
  kVPage = 0x01,
  kGxLow = 0x02,
  kGyLow = 0x04,
  kGyHigh = 0x05,
  kTsConfig = 0x06,
  kPalSel = 0x07,
  kBorder = 0x0F,
  kTileMapPage = 0x16,
  kTiles0Page = 0x17,
  kSpritesPage = 0x19,
  kTiles0X = 0x40, // each of the four offsets has two registers, and plane 1's are four after plane 0's
  kTiles0Y = 0x42,
};

// The TS-Configuration's picture: a plane of graphics (the Spectrum's, 16 or 256 colours, or text), two planes of 8x8
// tiles and three layers of sprites, all through a palette of 256 colours of 15 bits.
//
// Times are in 28 MHz clocks from the frame's start. A line is 448 pixels of 7 MHz and a frame 320 lines, a Pentagon's.
// Widths here are of 14 MHz's pixels, which only the text has.
class Video {
public:
  static constexpr int kPixelClocks = 2;
  static constexpr int kLineClocks = 448 * 4;
  static constexpr int kLines = 320;
  static constexpr int kFrameClocks = kLineClocks * kLines;
  static constexpr int kWidth = 720;
  static constexpr int kHeight = 288;
  static constexpr int kPaletteBytes = 512;
  static constexpr int kSpriteBytes = 512; // 85 of six bytes, and two over

  // `memory` is the whole of the machine's.
  Video(const Registers& registers, std::span<const std::uint8_t> memory);

  void reset();
  void begin_frame(bool render) { render_ = render, drawn_ = 0, ++frame_; }
  void run_until(int now);
  // A line begins: the registers are what they are for the whole of it.
  void begin_line(int line, bool new_y);
  // Takes up a change of page or mode at once.
  void latch();
  void end_frame() { run_until(kFrameClocks); }

  // Before a write to a page of memory: draws up to the beam if the page shows.
  void before_write(int page, int now) {
    if (((page ^ first_page_) & page_mask_) == 0) {
      run_until(now);
    }
  }
  void write_palette(std::size_t at, std::uint8_t value, int now);
  void write_sprites(std::size_t at, std::uint8_t value) { sprites_[at % kSpriteBytes] = value; }

  [[nodiscard]] std::span<const std::uint8_t> palette() const { return palette_; }
  [[nodiscard]] std::span<const std::uint8_t> sprites() const { return sprites_; }

  [[nodiscard]] emu::VideoView view() const;
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kBlankedPixels = 88 * 2;
  static constexpr int kBlankedLines = 32;
  static constexpr int kObjectWidth = kWidth / 2;

  // What shows inside the border, in pixels of the visible picture.
  struct Area {
    int left;
    int top;
    int width;
    int height;
  };

  void set_colour(std::size_t index);
  void compose_objects(int y);
  void draw_tiles(int plane, int y);
  // The sprites of one layer, from the one numbered `from`; gives the number after its last.
  int draw_sprites(int from, int y);
  void draw(int y, int from, int to);
  void draw_plane(int y, int from, int to);
  [[nodiscard]] int pair(int reg) const {
    return registers_[static_cast<std::size_t>(reg)] | ((registers_[static_cast<std::size_t>(reg) + 1] & 1) << 8);
  }

  const Registers& registers_;
  std::span<const std::uint8_t> memory_;
  std::array<std::uint8_t, kPaletteBytes> palette_{};
  std::array<std::uint8_t, kSpriteBytes> sprites_{};
  std::array<std::uint32_t, 256> colours_{};
  std::vector<std::uint32_t> picture_;

  Area area_{};
  int mode_ = 0;
  int first_page_ = 0; // of the plane's memory
  int page_mask_ = 0xFF;
  int row_ = 0;   // of the plane, on this line
  int drawn_ = 0; // clocks of the frame
  std::uint32_t frame_ = 0;
  bool render_ = true;
  std::array<std::uint8_t, kObjectWidth> objects_{}; // tiles and sprites; 0 in the low four bits is nothing
  std::array<std::uint8_t, kWidth> plane_{};
};

} // namespace vitrine::cores::tsconf
