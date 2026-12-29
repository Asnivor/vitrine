// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Raphael Nabet
// Derived from: MAME @ db241df3f0 src/devices/video/tms3556.cpp, tms3556.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/tms3556/tms3556.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// MAME's palette_device::RGB_3BIT: one bit per channel, the TMS3556's colour number's bit 0 red,
// bit 1 green and bit 2 blue (the bitmap port's bytes are named b, g, r for the bits they feed).
constexpr std::array<std::uint32_t, 8> kPalette = {
    0xFF000000u, // 0 black
    0xFFFF0000u, // 1 red
    0xFF00FF00u, // 2 green
    0xFFFFFF00u, // 3 yellow
    0xFF0000FFu, // 4 blue
    0xFFFF00FFu, // 5 magenta
    0xFF00FFFFu, // 6 cyan
    0xFFFFFFFFu, // 7 white
};

} // namespace

Tms3556::Tms3556() : vram_(kVramSize, 0), pixels_(static_cast<std::size_t>(kTotalWidth) * kTotalHeight, colour(0)) {
  reset();
}

std::uint32_t Tms3556::colour(int index) { return kPalette[static_cast<std::size_t>(index & 7)]; }

void Tms3556::power_on() {
  std::fill(vram_.begin(), vram_.end(), std::uint8_t{0});
  reset();
}

void Tms3556::reset() {
  control_regs_.fill(0);
  address_regs_.fill(0xFFFF);
  reg_ = 0;
  reg2_ = 0;
  row_col_written_ = false;
  bamp_written_ = false;
  colrow_ = 0;
  vdp_acmpxy_mode_ = DmaMode::Write;
  vdp_acmpxy_ = 0;
  vdp_acmp_ = 0;
  init_read_ = false;
  scanline_ = 0;
  blink_ = 0;
  blink_count_ = 0;
  bg_colour_ = 0;
  name_offset_ = 0;
  cg_flag_ = 0;
  char_line_counter_ = 0;
  dbl_h_phase_.fill(0);
  std::fill(pixels_.begin(), pixels_.end(), colour(0));
}

// ---- the CPU's ports ----

std::uint8_t Tms3556::vram_r() {
  if (bamp_written_) {
    bamp_written_ = false;
    vdp_acmpxy_mode_ = DmaMode::Write;
    if (init_read_) {
      vdp_acmp_ = address_regs_[1];
    } else {
      vdp_acmp_ = static_cast<std::uint16_t>(address_regs_[1] - 1);
    }
  }
  if (row_col_written_) {
    row_col_written_ = false;
    vdp_acmpxy_mode_ = DmaMode::Read;
    if (init_read_) {
      vdp_acmpxy_ = colrow_;
    } else {
      vdp_acmpxy_ = static_cast<std::uint16_t>(colrow_ - 1);
    }
  }
  init_read_ = false;
  reg_ = 0;

  std::uint8_t result = 0;
  if (vdp_acmpxy_mode_ == DmaMode::Read) {
    result = read_byte(vdp_acmpxy_);
    ++vdp_acmpxy_;
    if (vdp_acmpxy_ == address_regs_[7]) {
      vdp_acmpxy_ = address_regs_[1];
    }
  } else {
    result = read_byte(vdp_acmp_);
    ++vdp_acmp_;
    if (vdp_acmp_ == address_regs_[7]) {
      vdp_acmp_ = address_regs_[1];
    }
  }
  return result;
}

void Tms3556::vram_w(std::uint8_t data) {
  if (bamp_written_) {
    bamp_written_ = false;
    vdp_acmpxy_mode_ = DmaMode::Read;
    vdp_acmp_ = address_regs_[1];
  }
  if (row_col_written_) {
    row_col_written_ = false;
    vdp_acmpxy_mode_ = DmaMode::Write;
    vdp_acmpxy_ = colrow_;
  }
  if (vdp_acmpxy_mode_ == DmaMode::Write) {
    write_byte(vdp_acmpxy_, data);
    ++vdp_acmpxy_;
    if (vdp_acmpxy_ == address_regs_[7]) {
      vdp_acmpxy_ = address_regs_[1];
    }
  } else {
    write_byte(vdp_acmp_, data);
    ++vdp_acmp_;
    if (vdp_acmp_ == address_regs_[7]) {
      vdp_acmp_ = address_regs_[1];
    }
  }
  reg_ = 0;
}

std::uint8_t Tms3556::reg_r() {
  // MAME returns 0 here: the status bits (vblank, hblank) are not modelled.
  reg_ = reg2_;
  return 0;
}

void Tms3556::reg_w(std::uint8_t data) {
  if (reg_ == 0) {
    reg_ = static_cast<std::uint8_t>(data & 0x0f);
    reg2_ = static_cast<std::uint8_t>((data >> 4) & 0x0f);
  } else if (reg_ < 8) {
    control_regs_[reg_] = data;
    if (reg_ == 1 || reg_ == 2) {
      colrow_ = static_cast<std::uint16_t>((control_regs_[2] << 8) | control_regs_[1]);
      row_col_written_ = true;
    }
    reg_ = reg2_;
  } else {
    const int index = reg_ - 8;
    std::uint16_t value = static_cast<std::uint16_t>((control_regs_[2] << 8) | control_regs_[1]);
    if (reg_ >= 0x0b && reg_ <= 0x0e) {
      value = static_cast<std::uint16_t>(value + 2); // the generator tables' special offset
    } else {
      value = static_cast<std::uint16_t>(value + 1);
    }
    address_regs_[index] = value;
    if (reg_ == 9) {
      row_col_written_ = false;
      bamp_written_ = true;
    } else {
      row_col_written_ = false;
      bamp_written_ = false;
    }
    reg_ = reg2_;
  }
}

std::uint8_t Tms3556::initptr_r() {
  init_read_ = true;
  reg_ = 0;
  return 0xff;
}

// ---- redraw ----

void Tms3556::draw_line_empty(std::uint32_t* out) {
  const std::uint32_t fill = colour(bg_colour_);
  for (int x = 0; x < kTotalWidth; ++x) {
    out[x] = fill;
  }
}

void Tms3556::draw_line_text_common(std::uint32_t* out) {
  const std::uint8_t cm4 = control_regs_[7];
  const std::uint8_t cm2 = control_regs_[5];
  const int margin_color = (cm4 >> 5) & 0x7;
  int zone_bg = margin_color;
  bool zone_masked = (cm4 & 0x08) != 0; // CM4 bit 3: the zone's background masks the characters
  const std::uint16_t name_base = address_regs_[2];
  std::array<std::uint16_t, 4> pattern_base{};
  for (int i = 0; i < 4; ++i) {
    pattern_base[static_cast<std::size_t>(i)] = address_regs_[static_cast<std::size_t>(i + 3)];
  }

  for (int i = 0; i < kLeftBorder; ++i) {
    *out++ = colour(margin_color);
  }

  int name_offset = name_offset_;
  int dbl_w_phase = 0;
  for (int x = 0; x < 40; ++x) {
    const int name_hi = read_byte(static_cast<std::uint16_t>(name_base + name_offset));
    const int name_lo = read_byte(static_cast<std::uint16_t>(name_base + name_offset + 1));
    int fg = 0;
    int bg = 0;
    int pattern = 0;
    int dbl_w = 0;
    if ((name_lo & 0x7f) == 0x20) {
      // A delimiter sets the background colour of the zone that follows.
      fg = (name_hi >> 5) & 0x7;
      if (zone_masked && (cm2 & 0x20) != 0) {
        fg = zone_bg;
      }
      zone_bg = name_hi & 0x7;
      zone_masked = (name_hi & 0x08) != 0;
      bg = zone_bg;
      pattern = 0xff; // the delimiter cell is shown in its foreground colour
      dbl_w = 0;
      if (char_line_counter_ == 0) {
        dbl_h_phase_[static_cast<std::size_t>(x)] = 0;
      }
    } else {
      const int pattern_ix = ((name_hi >> 2) & 2) | ((name_hi >> 4) & 1);
      const bool alphanumeric = pattern_ix < 2 || (pattern_ix == 3 && (cm2 & 0x08) == 0);
      fg = (name_hi >> 5) & 0x7;
      int dbl_h = 0;
      if (alphanumeric) {
        if ((name_hi & 0x04) != 0) {
          bg = fg; // inverted colours
          fg = zone_bg;
        } else {
          bg = zone_bg;
        }
        dbl_w = (name_hi & 0x02) != 0 ? 1 : 0;
        dbl_h = (name_hi & 0x01) != 0 ? 1 : 0;
      } else {
        bg = name_hi & 0x7;
        zone_bg = bg; // mosaic background is a serial attribute
        dbl_w = 0;
        dbl_h = 0;
      }
      if ((name_lo & 0x80) != 0 && blink_ != 0) {
        fg = bg; // blink off half
      }
      if (dbl_h == 0) {
        pattern = read_byte(static_cast<std::uint16_t>(pattern_base[static_cast<std::size_t>(pattern_ix)] +
                                                       (name_lo & 0x7f) + 128 * char_line_counter_));
        if (char_line_counter_ == 0) {
          dbl_h_phase_[static_cast<std::size_t>(x)] = 0;
        }
      } else {
        if (dbl_h_phase_[static_cast<std::size_t>(x)] == 0) {
          pattern = read_byte(static_cast<std::uint16_t>(
              pattern_base[static_cast<std::size_t>(pattern_ix)] + (name_lo & 0x7f) +
              128 * (5 + (char_line_counter_ >> 1))));
        } else {
          pattern = read_byte(static_cast<std::uint16_t>(pattern_base[static_cast<std::size_t>(pattern_ix)] +
                                                         (name_lo & 0x7f) + 128 * (char_line_counter_ >> 1)));
        }
        if (char_line_counter_ == 0) {
          dbl_h_phase_[static_cast<std::size_t>(x)] = dbl_h_phase_[static_cast<std::size_t>(x)] == 0 ? 1 : 0;
        }
      }
      if (zone_masked && (cm2 & 0x20) != 0) {
        pattern = 0; // characters in a masked zone are displayed as spaces
      }
    }
    if (dbl_w == 0) {
      for (int pixel = 0; pixel < 8; ++pixel) {
        const int index = (pattern & 0x80) != 0 ? fg : bg;
        *out++ = colour(index);
        pattern <<= 1;
      }
      dbl_w_phase = 0;
    } else {
      if (dbl_w_phase != 0) {
        pattern <<= 4; // second phase: the right half
      }
      for (int pixel = 0; pixel < 4; ++pixel) {
        const int index = (pattern & 0x80) != 0 ? fg : bg;
        *out++ = colour(index);
        *out++ = colour(index);
        pattern <<= 1;
      }
      dbl_w_phase = dbl_w_phase == 0 ? 1 : 0;
    }
    name_offset += 2;
  }

  for (int i = 0; i < kRightBorder; ++i) {
    *out++ = colour(margin_color);
  }

  if (char_line_counter_ == 0) {
    name_offset_ = name_offset;
  }
}

void Tms3556::draw_line_bitmap_common(std::uint32_t* out) {
  const std::uint16_t name_base = address_regs_[2];
  for (int i = 0; i < kLeftBorder; ++i) {
    *out++ = colour(bg_colour_);
  }
  for (int x = 0; x < 40; ++x) {
    int name_b = read_byte(static_cast<std::uint16_t>(name_base + name_offset_));
    int name_g = read_byte(static_cast<std::uint16_t>(name_base + name_offset_ + 1));
    int name_r = read_byte(static_cast<std::uint16_t>(name_base + name_offset_ + 2));
    for (int pixel = 0; pixel < 8; ++pixel) {
      const int index = ((name_b >> 5) & 0x4) | ((name_g >> 6) & 0x2) | ((name_r >> 7) & 0x1);
      *out++ = colour(index);
      name_b <<= 1;
      name_g <<= 1;
      name_r <<= 1;
    }
    name_offset_ += 3;
  }
  for (int i = 0; i < kRightBorder; ++i) {
    *out++ = colour(bg_colour_);
  }
}

void Tms3556::draw_line_text(std::uint32_t* out) {
  if (char_line_counter_ == 0) {
    char_line_counter_ = 10;
  }
  --char_line_counter_;
  draw_line_text_common(out);
}

void Tms3556::draw_line_bitmap(std::uint32_t* out) {
  draw_line_bitmap_common(out);
  // The trailing byte of each bitmap line is loaded into CM4.
  const std::uint16_t addr = static_cast<std::uint16_t>(address_regs_[2] + name_offset_);
  control_regs_[7] = read_byte(addr);
  bg_colour_ = (control_regs_[7] >> 5) & 0x7;
  name_offset_ += 2;
}

void Tms3556::draw_line_mixed(std::uint32_t* out) {
  if (cg_flag_ != 0) {
    draw_line_bitmap_common(out);
    const std::uint16_t addr = static_cast<std::uint16_t>(address_regs_[2] + name_offset_);
    control_regs_[7] = read_byte(addr);
    bg_colour_ = (control_regs_[7] >> 5) & 0x7;
    cg_flag_ = (control_regs_[7] >> 4) & 0x1;
    name_offset_ += 2;
  } else {
    if (char_line_counter_ == 0) {
      char_line_counter_ = 10;
    }
    --char_line_counter_;
    draw_line_text_common(out);
    if (char_line_counter_ == 0) {
      // The trailing byte of each character row is loaded into CM4.
      const std::uint16_t addr = static_cast<std::uint16_t>(address_regs_[2] + name_offset_);
      control_regs_[7] = read_byte(addr);
      bg_colour_ = (control_regs_[7] >> 5) & 0x7;
      cg_flag_ = (control_regs_[7] >> 4) & 0x1;
      name_offset_ += 2;
    }
  }
}

void Tms3556::draw_line(int line) {
  std::uint32_t* out = pixels_.data() + static_cast<std::size_t>(line) * kTotalWidth;
  if (line < kTopBorder || line >= kTopBorder + active_height()) {
    draw_line_empty(out);
    cg_flag_ = 0;
  } else {
    switch (control_regs_[6] >> 6) {
    case kModeOff:
      draw_line_empty(out);
      break;
    case kModeText:
      draw_line_text(out);
      break;
    case kModeBitmap:
      draw_line_bitmap(out);
      break;
    case kModeMixed:
      draw_line_mixed(out);
      break;
    default:
      break;
    }
  }
}

void Tms3556::start_vblank() {
  if (blink_count_ != 0) {
    --blink_count_;
  }
  if (blink_count_ == 0) {
    blink_ = blink_ == 0 ? 1 : 0;
    blink_count_ = 60; // MAME's value: the real period is not documented
  }
  bg_colour_ = (control_regs_[7] >> 5) & 0x7;
  name_offset_ = 0;
  char_line_counter_ = 0;
  cg_flag_ = 0;
  dbl_h_phase_.fill(0);
}

void Tms3556::tick_line() {
  if (scanline_ == lines_per_frame() - 3) {
    start_vblank();
  }
  if (scanline_ >= 0 && scanline_ < kTotalHeight) {
    draw_line(scanline_);
  }
  ++scanline_;
  if (scanline_ >= lines_per_frame()) {
    scanline_ = 0;
  }
}

void Tms3556::sync_state(emu::StateArchive& archive) {
  archive.section("tms3556", 1, [&] {
    archive.sync_vector("vram", vram_);
    archive.sync_array("control_regs", std::span(control_regs_));
    archive.sync_array("address_regs", std::span(address_regs_));
    archive.sync("reg", reg_);
    archive.sync("reg2", reg2_);
    archive.sync("row_col_written", row_col_written_);
    archive.sync("bamp_written", bamp_written_);
    archive.sync("colrow", colrow_);
    archive.sync("vdp_acmpxy_mode", vdp_acmpxy_mode_);
    archive.sync("vdp_acmpxy", vdp_acmpxy_);
    archive.sync("vdp_acmp", vdp_acmp_);
    archive.sync("init_read", init_read_);
    archive.sync("scanline", scanline_);
    archive.sync("blink", blink_);
    archive.sync("blink_count", blink_count_);
    archive.sync("bg_colour", bg_colour_);
    archive.sync("name_offset", name_offset_);
    archive.sync("cg_flag", cg_flag_);
    archive.sync("char_line_counter", char_line_counter_);
    archive.sync_array("dbl_h_phase", std::span(dbl_h_phase_));
  });
}

} // namespace vitrine::devices
