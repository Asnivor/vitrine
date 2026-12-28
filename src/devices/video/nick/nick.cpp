// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Curt Coder (MAME)
// Derived from: MAME @ db241df3f0 src/mame/enterprise/nick.cpp (Curt Coder), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/video/nick/nick.h"

#include <span>

namespace vitrine::devices {

namespace {

// the mode byte
constexpr std::uint8_t kMbVirq = 0x80, kMbVres = 0x10, kMbReload = 0x01;
// the margins' alternate-colour bits
constexpr std::uint8_t kLmMsbAlt = 0x80, kLmLsbAlt = 0x40, kRmAltInd1 = 0x80, kRmAltInd0 = 0x40;

enum DisplayMode { kVsync = 0, kPixel = 1, kAttr = 2, kCh256 = 3, kCh128 = 4, kCh64 = 5, kUnused = 6, kLpixel = 7 };
enum ColourMode { k2Colour = 0, k4Colour = 1, k16Colour = 2, k256Colour = 3 };

int display_mode(std::uint8_t mb) { return (mb >> 1) & 7; }
int colour_mode(std::uint8_t mb) { return (mb >> 5) & 3; }
int bit(int v, int n) { return (v >> n) & 1; }

// The board's DAC: each gun a set of resistors (MAME's compute_resistor_weights with no pull-down: each
// bit's share of the full scale is its conductance's share of the sum).
std::uint8_t combine(std::span<const double> weights, std::span<const int> bits) {
  double sum = 0;
  for (std::size_t i = 0; i < weights.size(); ++i) {
    sum += weights[i] * bits[i];
  }
  return static_cast<std::uint8_t>(sum + 0.5);
}

} // namespace

Nick::Nick() {
  const double rg[] = {1.0 / 470, 1.0 / 220, 1.0 / 100};
  const double b[] = {1.0 / 220, 1.0 / 82};
  const double rg_sum = rg[0] + rg[1] + rg[2], b_sum = b[0] + b[1];
  const double wrg[] = {255 * rg[0] / rg_sum, 255 * rg[1] / rg_sum, 255 * rg[2] / rg_sum};
  const double wb[] = {255 * b[0] / b_sum, 255 * b[1] / b_sum};
  for (int i = 0; i < 256; ++i) {
    // R: 470R on bit 6, 220R on bit 3, 100R on bit 0; G: bits 7, 4, 1; B: 220R on bit 5, 82R on bit 2
    const int r[] = {bit(i, 6), bit(i, 3), bit(i, 0)};
    const int g[] = {bit(i, 7), bit(i, 4), bit(i, 1)};
    const int bl[] = {bit(i, 5), bit(i, 2)};
    palette_[static_cast<std::size_t>(i)] = 0xFF000000u | (std::uint32_t{combine(wrg, r)} << 16) |
                                            (std::uint32_t{combine(wrg, g)} << 8) | combine(wb, bl);
    pen_4col_[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(bit(i, 7) | (bit(i, 3) << 1));
    pen_16col_[static_cast<std::size_t>(i)] =
        static_cast<std::uint8_t>(bit(i, 7) | (bit(i, 3) << 1) | (bit(i, 5) << 2) | (bit(i, 1) << 3));
  }
  for (auto& b2 : bitmap_) {
    b2.assign(static_cast<std::size_t>(kLineWidth) * kLines, 0xFF000000u);
  }
  reset();
}

void Nick::reset() {
  lines_remaining_ = 0;
  lpt_flags_ = 0;
  // The LPL/LPH latches keep their values through reset, so the list starts from the address they
  // point at (on a cold boot that is the power-on 0x0000); EXOS's warm start relies on the
  // display list still being where it left it.
  lpt_addr_ = static_cast<std::uint16_t>((lpl_ << 4) | ((lph_ & 0x0F) << 12));
  render_line_ = 0;
  vsync_ = false;
  virq_ = false;
}

void Nick::write_port(std::uint8_t port, std::uint8_t value) {
  switch (port & 3) {
  case 0:
    fixbias_ = value;
    break;
  case 1:
    border_ = value;
    break;
  case 2:
    lpl_ = value;
    break;
  case 3: {
    const auto changed = static_cast<std::uint8_t>((value ^ lph_) & 0xC0);
    lph_ = value;
    if (changed != 0) {
      if ((value & 0x40) == 0) {
        lpt_flags_ = 0;
      } else {
        if ((changed & 0x40) != 0) {
          lpt_flags_ |= 0x80;  // starting the LPT clock restarts the list on the next line
        }
        if ((value & 0x80) == 0) {
          lpt_flags_ |= 0x40;  // RELOAD is active low
        }
      }
    }
    break;
  }
  }
}

void Nick::reload_lpt(const std::uint8_t* ram) {
  const auto at = [&](int i) { return ram[static_cast<std::uint16_t>(lpt_addr_ + i)]; };
  lpt_.sc = at(0);
  lpt_.mb = at(1);
  lpt_.lm = at(2);
  lpt_.rm = at(3);
  lpt_.ld1l = at(4);
  lpt_.ld1h = at(5);
  lpt_.ld2l = at(6);
  lpt_.ld2h = at(7);
  for (int i = 0; i < 8; ++i) {
    lpt_.col[static_cast<std::size_t>(i)] = at(8 + i);
  }
}

void Nick::write_border(int slots) {
  for (int i = 0; i < slots * 16; ++i) {
    write_pixel(border_);
  }
}

void Nick::do_left_margin() { write_border(lpt_.lm & 0x3F); }

void Nick::do_right_margin() {
  const int right = lpt_.rm & 0x3F;
  if (right < kSlots) {
    write_border(kSlots - right);
  }
}

int Nick::colour_index(int pen) const {
  // palette entries 8-15 are the fixed bias's: its five bits above the pen's low three
  return (pen & 8) != 0 ? ((fixbias_ & 0x1F) << 3) | (pen & 7) : lpt_.col[static_cast<std::size_t>(pen & 7)];
}

void Nick::pixels_2colour(int pen0, int pen1, std::uint8_t data, int width) {
  const int c[2] = {colour_index(pen0), colour_index(pen1)};
  for (int i = 0; i < 8; ++i) {
    const int idx = c[bit(data, 7)];
    for (int w = 0; w < width; ++w) {
      write_pixel(idx);
    }
    data = static_cast<std::uint8_t>(data << 1);
  }
}

// A byte of graphics in the line's colour depth; `scale` 2 in the LPIXEL, attribute and character modes.
void Nick::write_pixels(std::uint8_t data, int scale, int char_idx, bool char_mode) {
  switch (colour_mode(lpt_.mb)) {
  case k2Colour: {
    int pen = 0;
    if ((lpt_.lm & kLmMsbAlt) != 0) {
      pen |= (data & 0x80) != 0 ? 2 : 0;
      data &= 0x7F;
    }
    if ((lpt_.lm & kLmLsbAlt) != 0) {
      pen |= (data & 0x01) != 0 ? 4 : 0;
      data &= 0xFE;
    }
    if (char_mode) {
      if ((lpt_.rm & kRmAltInd0) != 0 && bit(char_idx, 7) != 0) {
        pen |= 2;
      }
      if ((lpt_.rm & kRmAltInd1) != 0 && bit(char_idx, 6) != 0) {
        pen |= 4;
      }
    }
    pixels_2colour(pen, pen | 1, data, scale);
    break;
  }
  case k4Colour:
    if ((lpt_.lm & kLmMsbAlt) != 0) {
      data &= 0x7F;
    }
    if ((lpt_.lm & kLmLsbAlt) != 0) {
      data &= 0xFE;
    }
    for (int i = 0; i < 4; ++i) {
      const int idx = lpt_.col[pen_4col_[data] & 3];
      for (int w = 0; w < 2 * scale; ++w) {
        write_pixel(idx);
      }
      data = static_cast<std::uint8_t>(data << 1);
    }
    break;
  case k16Colour:
    if ((lpt_.lm & kLmMsbAlt) != 0) {
      data &= 0x7F;
    }
    if ((lpt_.lm & kLmLsbAlt) != 0) {
      data &= 0xFE;
    }
    for (int i = 0; i < 2; ++i) {
      const int idx = colour_index(pen_16col_[data]);
      for (int w = 0; w < 4 * scale; ++w) {
        write_pixel(idx);
      }
      data = static_cast<std::uint8_t>(data << 1);
    }
    break;
  default:  // 256 colours
    if ((lpt_.lm & kLmMsbAlt) != 0) {
      data &= 0x7F;
    }
    if ((lpt_.lm & kLmLsbAlt) != 0) {
      data &= 0xFE;
    }
    for (int w = 0; w < 8 * scale; ++w) {
      write_pixel(data);
    }
    break;
  }
}

void Nick::do_display(const std::uint8_t* ram) {
  const int slots = (lpt_.rm & 0x3F) - (lpt_.lm & 0x3F);
  if (slots <= 0) {
    return;
  }
  const auto rd = [ram](std::uint16_t a) { return ram[a]; };
  switch (display_mode(lpt_.mb)) {
  case kPixel:
    for (int i = 0; i < slots; ++i) {
      const auto a = rd(ld1_++);
      const auto b = rd(ld1_++);
      write_pixels(a, 1, 0, false);
      write_pixels(b, 1, 0, false);
    }
    break;
  case kLpixel:
    for (int i = 0; i < slots; ++i) {
      const auto a = rd(ld1_++);
      write_pixels(a, 2, a, false);
    }
    break;
  case kAttr:
    for (int i = 0; i < slots; ++i) {
      const auto attr = rd(ld1_++);
      const auto pixels = rd(ld2_++);
      pixels_2colour(attr >> 4, attr & 0x0F, pixels, 2);
    }
    break;
  case kCh256:
  case kCh128:
  case kCh64: {
    const int m = display_mode(lpt_.mb);
    for (int i = 0; i < slots; ++i) {
      const auto ch = rd(ld1_++);
      // the character's row: LD2 above the character code's bits (8, 7 or 6 of them)
      const auto a = m == kCh256   ? static_cast<std::uint16_t>(((ld2_ & 0xFF) << 8) | ch)
                     : m == kCh128 ? static_cast<std::uint16_t>(((ld2_ & 0x1FF) << 7) | (ch & 0x7F))
                                   : static_cast<std::uint16_t>(((ld2_ & 0x3FF) << 6) | (ch & 0x3F));
      write_pixels(rd(a), 2, ch, true);
    }
    break;
  }
  default:
    break;
  }
}

bool Nick::line(const std::uint8_t* ram) {
  // Nick re-reads the line parameter entry on every scanline
  reload_lpt(ram);
  virq_ = (lpt_.mb & kMbVirq) != 0;

  const int mode = display_mode(lpt_.mb);
  const bool vsync = mode == kVsync;
  // the frame is the display list's: the picture restarts at a vertical sync entry
  new_frame_ = vsync && !vsync_;
  if (new_frame_) {
    frame_ ^= 1;
    render_line_ = 0;
  } else if (render_line_ < kLines) {
    ++render_line_;
  }
  vsync_ = vsync;

  if (render_line_ < kLines) {
    dest_ = bitmap_[static_cast<std::size_t>(frame_)].data() + static_cast<std::ptrdiff_t>(render_line_) * kLineWidth;
    dest_pos_ = 0;
    dest_max_ = kLineWidth;
  } else {
    dest_pos_ = dest_max_ = 0;
  }

  // LD1 reloads on an entry's first line, or on every line when VRES is clear (each line the same data)
  if (lines_remaining_ <= 0 || (lpt_.mb & kMbVres) == 0) {
    ld1_ = static_cast<std::uint16_t>(lpt_.ld1l | (lpt_.ld1h << 8));
  }
  if (mode >= kCh256 && mode <= kCh64) {
    ++ld2_;
  }
  if (lines_remaining_ <= 0) {
    ld2_ = static_cast<std::uint16_t>(lpt_.ld2l | (lpt_.ld2h << 8));
    lines_remaining_ = 0x100 - lpt_.sc;
  }

  if (vsync) {
    while (dest_pos_ < dest_max_) {
      write_pixel(0);  // the whole line blank
    }
  } else {
    do_left_margin();
    do_display(ram);
    do_right_margin();
    while (dest_pos_ < dest_max_) {
      write_pixel(border_);
    }
  }

  --lines_remaining_;
  if (lines_remaining_ == 0 || (lpt_flags_ & 0x80) != 0) {
    // the entry's lines are done: the next entry, or the list's start again
    if ((lph_ & 0x40) != 0) {
      if ((lpt_.mb & kMbReload) == 0 && (lpt_flags_ & 0x40) == 0) {
        lpt_addr_ = static_cast<std::uint16_t>((lpt_addr_ + 0x10) & 0xFFF0);
      } else {
        lpt_addr_ = static_cast<std::uint16_t>((lpl_ << 4) | ((lph_ & 0x0F) << 12));
      }
    }
  }
  lpt_flags_ = static_cast<std::uint8_t>((lph_ & ((~lph_) >> 1)) & 0x40);
  return virq_;
}

void Nick::sync_state(emu::StateArchive& ar) {
  ar.section("Nick", 2, [&] {
    ar.sync("LinesRemaining", lines_remaining_);
    ar.sync("RenderLine", render_line_);
    ar.sync("Vsync", vsync_);
    ar.sync("Virq", virq_);
    ar.sync("FixBias", fixbias_);
    ar.sync("Border", border_);
    ar.sync("Lpl", lpl_);
    ar.sync("Lph", lph_);
    ar.sync("LptFlags", lpt_flags_);
    ar.sync("LptAddr", lpt_addr_);
    ar.sync("Ld1", ld1_);
    ar.sync("Ld2", ld2_);
    ar.sync("Sc", lpt_.sc);
    ar.sync("Mb", lpt_.mb);
    ar.sync("Lm", lpt_.lm);
    ar.sync("Rm", lpt_.rm);
    ar.sync_array("Col", std::span(lpt_.col));
    ar.sync("Frame", frame_);
    ar.sync("NewFrame", new_frame_);
  });
}

} // namespace vitrine::devices
