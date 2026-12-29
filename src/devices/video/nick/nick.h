// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Curt Coder (MAME)
// Derived from: MAME @ db241df3f0 src/mame/enterprise/nick.cpp, nick.h (Curt Coder), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// Nick, the Enterprise 64/128's video chip, a scanline at a time. Each 64 us line it re-reads the current
// 16-byte entry of the line parameter table (LPT) from its 64 KB of video RAM (pages FC-FF): the lines left
// in the entry (two's complement), the mode byte (VINT, colour depth, VRES, display mode, reload), the left
// and right margins (in 16-pixel slots; the alternate-colour bits), the two line data pointers and eight
// palette entries. The display modes: vertical sync, pixel, attribute, 256/128/64-character and LPIXEL; the
// colour depths 2, 4, 16 and 256, with the fixed bias for palette entries 8-15. The mode byte's VINT bit is
// the video interrupt (Dave's INT1). The frame is the display list's: the picture restarts at each vertical
// sync entry.
//
// Ports (0x80-0x83, mirrored to 0x8F): fixed bias, border, LPT address bits 4-11, LPT address bits 12-15 with
// bit 6 clocking the list and bit 7 (low) reloading it.
class Nick {
public:
  static constexpr int kSlots = 64;                       // 16-pixel slots in a line
  static constexpr int kLineWidth = kSlots * 16;          // 1024 pixels of 16 MHz
  static constexpr int kLines = 312;                      // the raster's lines
  static constexpr int kVisibleLeft = 112, kVisibleWidth = 800;  // what a TV shows (MAME's visible area)
  static constexpr int kVisibleTop = 32, kVisibleHeight = 280;
  static constexpr int kCpuCyclesPerLine = 256;           // 64 us at the Z80's 4 MHz

  Nick();

  void reset();
  void write_port(std::uint8_t port, std::uint8_t value);

  // One scanline from the video RAM (64 KB); returns the VINT level for this line.
  bool line(const std::uint8_t* video_ram);

  // The last complete picture (the whole 1024 x 312 raster; the visible window is given above).
  [[nodiscard]] const std::uint32_t* frame() const { return bitmap_[frame_ ^ 1].data(); }
  [[nodiscard]] bool video_irq() const { return virq_; }
  // The last line began a new picture (a vertical sync entry after other lines).
  [[nodiscard]] bool new_frame() const { return new_frame_; }
  // Ends the picture with no vertical sync (a display list without one, or the list's clock stopped).
  void end_frame() {
    frame_ ^= 1;
    render_line_ = 0;
  }
  [[nodiscard]] std::uint16_t lpt_address() const { return lpt_addr_; }

  // The 8-bit Enterprise colour (R at bits 0, 3, 6; G at 1, 4, 7; B at 2, 5) as 0xAARRGGBB, through the
  // board's resistor weights (MAME's).
  [[nodiscard]] std::uint32_t colour(std::uint8_t index) const { return palette_[index]; }

  void sync_state(emu::StateArchive& ar);

private:
  struct Lpt {
    std::uint8_t sc = 0, mb = 0, lm = 0, rm = 0, ld1l = 0, ld1h = 0, ld2l = 0, ld2h = 0;
    std::array<std::uint8_t, 8> col{};
  };

  void reload_lpt(const std::uint8_t* ram);
  void write_pixel(int index) {
    if (dest_pos_ < dest_max_) {
      dest_[dest_pos_++] = palette_[static_cast<std::uint8_t>(index)];
    }
  }
  void write_border(int slots);
  void do_left_margin();
  void do_right_margin();
  void do_display(const std::uint8_t* ram);
  [[nodiscard]] int colour_index(int pen) const;
  void pixels_2colour(int pen0, int pen1, std::uint8_t data, int width);
  void write_pixels(std::uint8_t data, int scale, int char_idx, bool char_mode);

  std::array<std::uint32_t, 256> palette_{};
  std::array<std::uint8_t, 256> pen_4col_{}, pen_16col_{};
  std::array<std::vector<std::uint32_t>, 2> bitmap_;
  std::uint32_t* dest_ = nullptr;
  int dest_pos_ = 0, dest_max_ = 0;

  Lpt lpt_;
  int lines_remaining_ = 0;
  int render_line_ = 0;
  bool vsync_ = false;
  bool virq_ = false;
  bool new_frame_ = false;
  std::uint8_t fixbias_ = 0, border_ = 0, lpl_ = 0, lph_ = 0xF0;
  std::uint8_t lpt_flags_ = 0;
  std::uint16_t lpt_addr_ = 0;
  std::uint16_t ld1_ = 0, ld2_ = 0;
  int frame_ = 0;
};

} // namespace vitrine::devices
