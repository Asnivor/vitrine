// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pc8801.cpp (bitmap modes and palette)
// Derived from: MAME @ db241df3f0 src/mame/nec/pc8001.cpp (mkII packed graphics)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc88/video.h"

#include <algorithm>

namespace vitrine::cores::pc88 {
namespace {
constexpr std::uint32_t kPalette[] = {0xff000000, 0xff0000ff, 0xffff0000, 0xffff00ff,
                                      0xff00ff00, 0xff00ffff, 0xffffff00, 0xffffffff};

// The pixel clocks: the 14.318 MHz crystal for the 15 kHz modes, and half of the PC-8801FH's 42.1052 MHz
// oscillator for the 24 kHz ones (MAME pc8801.cpp, PIXEL_CLOCK_15KHz and PIXEL_CLOCK_24KHz).
constexpr int kPixelHz15 = 14'318'182;
constexpr int kPixelHz24 = 21'052'600;

devices::CrtMonitor::Profile profile(bool high) {
  // 256 and 448 lines: the 25-row frames N88-BASIC programs, measured at 62.422 Hz and 55.416 Hz on a PC-8801FH
  // (Crazy Unit, "PC-8801": vertical frequency).
  const int lines = high ? 448 : 256;
  const int dots = high ? Video::kDots24 : Video::kDots15;
  devices::CrtMonitor::Profile tube;
  tube.line_pixels = tube.buffer_width = dots;
  tube.h_pulse_centre = 44;
  tube.pixel_hz = high ? kPixelHz24 : kPixelHz15;
  tube.field_lines = lines;
  tube.buffer_lines = 2 * lines;
  tube.trim_left = tube.trim_right = (dots - 720) / 2;
  // The tube starts at the end of VSYNC and draws two rows per raster.
  const int visible = high ? 432 : 240;
  tube.trim_top = lines - visible - 6;
  tube.trim_bottom = lines - visible + 6;
  return tube;
}

} // namespace

Video::Video(bool high) : high_(high), lines_(high ? 448 : 256), active_(high ? 400 : 200), monitor_(profile(high)) {}

void Video::reset() {
  crt_ = {};
  control_ = 0x31;
  wide_ = false;
  mask_ = background_ = 0;
  std::copy_n(kPalette, 8, palette_.begin());
  palette_[8] = kPalette[0];
}

void Video::palette(int index, int value, bool analogue) {
  if (!analogue) {
    palette_[index] = kPalette[value & 7];
    return;
  }
  // SR palram_w writes green separately from red and blue.
  auto& pen = palette_[(value & 128) != 0 ? 8 : index];
  const auto expand = [](int component) { return static_cast<unsigned>((component & 7) * 255 / 7); };
  if ((value & 64) != 0) {
    pen = (pen & 0xFFFF00FF) | (expand(value) << 8);
  } else {
    pen = (pen & 0xFF00FF00) | (expand(value >> 3) << 16) | expand(value);
  }
}

void Video::mix(int y) {
  const bool colour = (control_ & 16) != 0;
  const bool mono400 = high_ && !colour && (control_ & 1) == 0;
  const int line = high_ && !mono400 ? y / 2 : y;
  const int scale = wide_ ? 2 : 1;
  for (int column = 0; column < 80; ++column) {
    const int cell = wide_ ? column & ~1 : column;
    const int glyph = (mask_ & 1) != 0 ? 0 : crt_.pattern(cell, y % crt_.height(), font_, high_);
    const int ink = crt_.colour(cell);
    const int offset = (line % 200) * 80 + column;
    for (int x = 0; x < 8; ++x) {
      const int bit = 0x80 >> x;
      int pen = 0;
      if ((control_ & 8) != 0) { // graphics display enable
        if (packed_) {
          // MAME pc8001mk2_state::screen_update. Four pairs per
          // byte, with port 31 bit 2 selecting magenta or white.
          constexpr int kPackedPens[] = {0, 2, 4, 3, 0, 2, 4, 7};
          const int pair = (gram_[offset] >> (6 - (x & 6))) & 3;
          pen = (mask_ & 2) == 0 ? kPackedPens[(control_ & 4) | pair] : 0;
        } else if (mono400) {
          pen = (gram_[offset + (line >= 200 ? kPlane : 0)] & bit) != 0 ? 7 : 0;
        } else {
          for (int plane = 0; plane < 3; ++plane) {
            if ((gram_[offset + plane * kPlane] & bit) != 0) {
              pen |= 1 << plane;
            }
          }
          if (!colour) {
            pen = (pen & ~(mask_ >> 1)) != 0 ? 7 : 0;
          }
        }
      }
      const int dot = column * 8 + x;
      const bool text = (glyph & (0x80 >> ((dot / scale) & 7))) != 0;
      if (text) {
        pixels_[dot] = kPalette[ink];
      } else if (packed_) {
        pixels_[dot] = kPalette[pen];
      } else if (colour) {
        pixels_[dot] = palette_[pen];
      } else {
        pixels_[dot] = kPalette[pen == 0 ? (background_ >> 4) & 7 : ink == 0 ? 7 : ink];
      }
    }
  }
}

void Video::line(int raster, bool render) {
  const int y = raster - (lines() - active()) / 2;
  if (raster == 0) {
    crt_.begin_frame();
    crt_.request(0);
  }
  const bool visible = y >= 0 && y < active();
  if (visible && y % crt_.height() == 0) {
    const int row = y / crt_.height();
    crt_.latch(row);
    crt_.request(row + 1);
  }
  if (render && visible) {
    mix(y);
  }
  const int dots = this->dots();
  for (int dot = 0; dot < dots; ++dot) {
    const int x = dot - (dots - 640) / 2;
    const auto rgb = visible && x >= 0 && x < 640 ? pixels_[x] : palette_[8];
    monitor_.video_clock(rgb, dot >= dots - 76 && dot < dots - 12, raster < 3, render);
  }
}

emu::VideoView Video::view() const {
  return {monitor_.picture().data(),
          monitor_.width(),
          monitor_.height(),
          monitor_.width(),
          monitor_.width(),
          monitor_.virtual_height(),
          2};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    monitor_.sync_state(archive);
    crt_.sync_state(archive);
    archive.sync_array("gram", std::span(gram_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("control", control_);
    archive.sync("mask", mask_);
    archive.sync("background", background_);
    archive.sync("wide", wide_);
  });
}
} // namespace vitrine::cores::pc88
