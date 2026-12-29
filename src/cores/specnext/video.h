// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Andrei I. Holub
// Derived from: MAME @ db241df3f0
//               src/mame/sinclair/next/specnext.cpp, specnext_layer2.cpp, specnext_lores.cpp, specnext_tiles.cpp
//               and src/mame/sinclair/screen_ula.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/specnext/palette.h"
#include "cores/specnext/sprites.h"
#include "cores/specnext/timing.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::specnext {

using Registers = std::array<std::uint8_t, 256>;

// The Next's picture: the ULA (with Timex's modes, ULA+, more colours and the 128x96 "LoRes" screens), the tilemap,
// Layer 2 and the sprites, mixed pixel by pixel. The registers are the machine's: it calls run_until() before it
// changes one that shows, so a change within a line (the copper's) falls where the beam is.
//
// Times are in 28 MHz clocks from the frame's start. Widths here are of the finest pixels, 14 MHz: 512 of them to the
// ULA's 256, 640 to the wide layers' 320.
class Video {
public:
  static constexpr int kWidth = 720;
  static constexpr int kMostLines = 288;

  // `memory` is the whole of the machine's.
  Video(const Registers& registers, std::span<const std::uint8_t> memory);

  void reset();
  void begin_frame(const Timing& timing);
  void run_until(int now);
  // Before a write to the memory that the ULA and the tilemap show: draws up to the character that the beam is in.
  void before_write(int now) { run_until(now & ~(kCharacter * 2 - 1)); }
  void end_frame();
  void set_render(bool on) { render_ = on; }

  // What isn't in a register of its own.
  void set_border(std::uint8_t colour) { border_ = colour & 7; }
  [[nodiscard]] std::uint8_t border() const { return border_; }
  void set_timex(std::uint8_t mode) { timex_ = mode; } // port &FF
  void set_shadow_screen(bool on) { shadow_screen_ = on; }
  void set_layer2(bool on) { layer2_on_ = on; }
  void set_ula_plus(bool on) { ula_plus_ = on; }

  // Registers &18-&1C: four values for each layer's window, written and read in turn.
  void write_clip(int layer, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_clip(int layer) const;
  void reset_clip_indexes(std::uint8_t which);
  [[nodiscard]] std::uint8_t clip_indexes() const;

  [[nodiscard]] Palette& palette() { return palette_; }
  [[nodiscard]] Sprites& sprites() { return sprites_; }

  [[nodiscard]] emu::VideoView view() const;
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kCharacter = 16; // pixels
  static constexpr int kClipLayer2 = 0;
  static constexpr int kClipSprites = 1;
  static constexpr int kClipUla = 2;
  static constexpr int kClipTiles = 3;

  // A layer's pixel: a colour with Palette's bits, and these. 0 is transparent.
  static constexpr std::uint16_t kOpaque = 0x8000;
  static constexpr std::uint16_t kBorder = 0x4000;   // the ULA's border, which is behind every layer
  static constexpr std::uint16_t kBehindUla = 0x2000; // a tile
  using LayerLine = std::array<std::uint16_t, kWidth>;

  struct Clip {
    std::uint8_t x1 = 0;
    std::uint8_t x2 = 0;
    std::uint8_t y1 = 0;
    std::uint8_t y2 = 0;
  };

  void draw(int line, int from, int to);
  void draw_ula(int y, int from, int to);
  void draw_ula_pixels(int y, int from, int to);
  void draw_hires_pixels(int y, int from, int to);
  void draw_lores_pixels(int y, int from, int to);
  void draw_tiles(int y, int from, int to);
  void draw_layer2(int y, int from, int to);
  void draw_sprites(int y, int from, int to);
  void mix(std::uint32_t* out, int from, int to) const;
  [[nodiscard]] std::uint16_t mix_pixel(std::size_t x) const;
  [[nodiscard]] std::uint16_t blend_pixel(std::size_t x) const;
  [[nodiscard]] std::uint16_t merge_ula(std::uint16_t ula, std::uint16_t tile) const;

  struct Inks {
    std::uint16_t paper;
    std::uint16_t ink;
  };
  [[nodiscard]] Inks inks(std::uint8_t attribute) const;
  [[nodiscard]] std::uint16_t shown(std::uint16_t colour) const;
  [[nodiscard]] const std::uint8_t* ula_screen() const;

  const Registers& registers_;
  std::span<const std::uint8_t> memory_;
  Palette palette_;
  Sprites sprites_;
  std::array<Clip, 4> clips_{};
  std::array<std::uint8_t, 4> clip_index_{};
  std::uint8_t border_ = 0;
  std::uint8_t timex_ = 0;
  bool shadow_screen_ = false;
  bool layer2_on_ = false;
  bool ula_plus_ = false;
  std::uint8_t flash_ = 0; // frames

  Timing timing_ = timing_for(kTimingPlus3, false);
  int drawn_ = 0; // pixels of the frame, the raster's blanked ones too
  int height_ = kMostLines;
  bool render_ = true;
  Sprites::Line sprite_line_{};
  LayerLine ula_{};
  LayerLine tiles_{};
  LayerLine layer2_{};
  LayerLine sprite_pixels_{};
  std::array<std::uint32_t, 512> colours_{};
  std::vector<std::uint32_t> picture_;
};

} // namespace vitrine::cores::specnext
