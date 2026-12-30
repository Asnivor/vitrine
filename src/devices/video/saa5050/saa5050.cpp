// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/teletext.cpp, GPL-3.0

#include "devices/video/saa5050/saa5050.h"

namespace vitrine::devices {

namespace {

#define _ 0
#define X 1
#define ROW(A, B, C, D, E, F) ((A) << 0 | (B) << 1 | (C) << 2 | (D) << 3 | (E) << 4 | (F) << 5)
using AlphaFont = std::uint8_t[96][10];
constexpr AlphaFont kAlphaFont = {
#include "devices/video/saa5050/saa5050_font.inl"
};
#undef _
#undef X
#undef ROW

constexpr int kFlashOffFrames = 16;
constexpr int kFlashCycleFrames = 64;

std::uint8_t graphics_byte(std::uint8_t ch, unsigned y, std::uint8_t blank_columns, unsigned blank_rows) {
  if ((blank_rows & (1u << y)) != 0) {
    return 0;
  }
  std::uint8_t lmask, rmask;
  if (y < 3) {
    lmask = 1 << 0;
    rmask = 1 << 1;
  } else if (y < 7) {
    lmask = 1 << 2;
    rmask = 1 << 3;
  } else {
    lmask = 1 << 4;
    rmask = 1 << 6;
  }
  std::uint8_t byte = 0;
  if ((ch & lmask) != 0) {
    byte |= 7 << 0;
  }
  if ((ch & rmask) != 0) {
    byte |= 7 << 3;
  }
  return static_cast<std::uint8_t>(byte & ~blank_columns);
}

std::uint8_t font_byte(const AlphaFont& alpha, int charset, std::uint8_t ch, unsigned y) {
  if (charset == 2 && (ch & 0x20) != 0) {  // separated
    return graphics_byte(ch, y, 1 << 0 | 1 << 3, 1 << 2 | 1 << 6 | 1 << 9);
  }
  if (charset == 1 && (ch & 0x20) != 0) {  // contiguous
    return graphics_byte(ch, y, 0, 0);
  }
  return alpha[ch - 32][y];
}

// A glyph row (0-19) as twelve half-dots: every dot doubled
std::uint16_t wide_row(const AlphaFont& alpha, int charset, std::uint8_t ch, int y) {
  std::uint16_t w = 0;
  if (y >= 0 && y < 20) {
    const std::uint8_t byte = font_byte(alpha, charset, ch, static_cast<unsigned>(y / 2));
    for (int i = 0; i < 6; ++i) {
      if ((byte & (1 << i)) != 0) {
        w |= static_cast<std::uint16_t>(3 << (i * 2));
      }
    }
  }
  return w;
}

// Character rounding: a half-dot filled where a diagonal joins this row to the next (or the one before),
// as the chip does; the graphics characters aren't rounded
std::uint16_t rounded_row(const AlphaFont& alpha, int charset, std::uint8_t ch, int y) {
  const std::uint16_t a = wide_row(alpha, charset, ch, y);
  if (charset != 0 && (ch & 0x20) != 0) {
    return a;
  }
  const std::uint16_t b = wide_row(alpha, charset, ch, y - 1 + (y % 2) * 2);
  return static_cast<std::uint16_t>(a | ((a >> 1) & b & ~(b >> 1)) | ((a << 1) & b & ~(b << 1)));
}

} // namespace

struct Saa5050::Font {
  std::uint16_t rows[3][96][20];
  explicit Font(const AlphaFont& alpha) {
    for (int cs = 0; cs < 3; ++cs) {
      for (int ch = 32; ch < 128; ++ch) {
        for (int y = 0; y < 20; ++y) {
          rows[cs][ch - 32][y] = rounded_row(alpha, cs, static_cast<std::uint8_t>(ch), y);
        }
      }
    }
  }
};

const Saa5050::Font& Saa5050::standard_font() {
  static const Font kFont(kAlphaFont);
  return kFont;
}

Saa5050::Saa5050() : font_(&standard_font()) {
  end_of_line();
  raster_ = 0;
}

Saa5050::Saa5050(std::span<const std::uint8_t> characters) : Saa5050() {
  AlphaFont alpha = {};
  for (std::size_t index = 0; index < characters.size() && index < kCharacterBytes; ++index) {
    std::uint8_t dots = 0;
    for (int dot = 0; dot < 5; ++dot) {
      if (((characters[index] >> (4 - dot)) & 1) != 0) {
        dots = static_cast<std::uint8_t>(dots | (2 << dot)); // after the blank column on the left
      }
    }
    alpha[index / 10][index % 10] = dots;
  }
  own_font_ = std::make_shared<const Font>(alpha);
  font_ = own_font_.get();
}

void Saa5050::byte(std::uint8_t value, bool dispen) {
  value &= 0x7F;
  Output* out = &output_[write_index_];
  out[0].fg = fg_;
  out[1].fg = fg_;
  std::uint16_t data0 = 0, data1 = 0;
  bool glyph = value >= 32;
  if (!glyph) {
    if (!conceal_ && hold_) {
      data0 = last_graphics_data0_;
      data1 = last_graphics_data1_;
    }
    switch (value) {
    case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
      fg_ = value;
      charset_ = kAlpha;
      conceal_ = false;
      last_graphics_data0_ = last_graphics_data1_ = 0;
      break;
    case 0x08: text_visible_ = frame_flash_visible_; break;  // flash
    case 0x09: text_visible_ = true; break;                  // steady
    case 0x0C:  // normal height
      if (raster_shift_ != 0) {
        data0 = data1 = 0;
        last_graphics_data0_ = last_graphics_data1_ = 0;
      }
      raster_shift_ = 0;
      break;
    case 0x0D:  // double height
      if (raster_shift_ != 1) {
        data0 = data1 = 0;
        last_graphics_data0_ = last_graphics_data1_ = 0;
      }
      any_double_height_ = true;
      raster_shift_ = 1;
      break;
    case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
      fg_ = value & 7;
      conceal_ = false;
      charset_ = graphics_charset_;
      break;
    case 0x18:  // conceal: shown as a space
      conceal_ = true;
      glyph = true;
      break;
    case 0x19:
      graphics_charset_ = kContiguous;
      if (charset_ == kSeparated) {
        charset_ = graphics_charset_;
      }
      break;
    case 0x1A:
      graphics_charset_ = kSeparated;
      if (charset_ == kContiguous) {
        charset_ = graphics_charset_;
      }
      break;
    case 0x1C: bg_ = 0; break;    // black background
    case 0x1D: bg_ = fg_; break;  // new background
    case 0x1E:                    // hold graphics
      hold_ = true;
      data0 = last_graphics_data0_;
      data1 = last_graphics_data1_;
      break;
    case 0x1F: hold_ = false; break;
    default: break;
    }
    if (!hold_) {
      last_graphics_data0_ = last_graphics_data1_ = 0;
    }
  }
  if (glyph) {
    const auto glyph_raster = static_cast<std::uint8_t>((raster_ + raster_offset_) >> raster_shift_);
    data0 = data1 = 0;
    if (glyph_raster < 20 && !conceal_ && text_visible_) {
      const auto& rows = font_->rows[charset_][value - 32];
      data0 = rows[glyph_raster];
      const int next = glyph_raster + (1 >> raster_shift_);
      data1 = next < 20 ? rows[next] : 0;
    }
    if ((value & 0x20) != 0 && charset_ != kAlpha && !conceal_) {
      last_graphics_data0_ = data0;
      last_graphics_data1_ = data1;
    }
  }
  if (!dispen) {
    data0 = data1 = 0;
  }
  out[0].bg = bg_;
  out[0].data0 = static_cast<std::uint8_t>(data0 & 0x3F);
  out[0].data1 = static_cast<std::uint8_t>(data1 & 0x3F);
  out[1].bg = bg_;
  out[1].data0 = static_cast<std::uint8_t>((data0 >> 6) & 0x3F);
  out[1].data1 = static_cast<std::uint8_t>((data1 >> 6) & 0x3F);
  write_index_ = static_cast<std::uint8_t>((write_index_ + 2) & 7);
}

Saa5050::Dots Saa5050::emit(bool odd_row) {
  const BothRows rows = emit_both();
  return {rows.fg, rows.bg, odd_row ? rows.odd : rows.even};
}

Saa5050::BothRows Saa5050::emit_both() {
  const Output& o = output_[read_index_];
  read_index_ = static_cast<std::uint8_t>((read_index_ + 1) & 7);
  return {o.fg, o.bg, o.data0, o.data1};
}

void Saa5050::start_of_line() {
  conceal_ = false;
  fg_ = 7;
  bg_ = 0;
  graphics_charset_ = kContiguous;
  charset_ = kAlpha;
  last_graphics_data0_ = last_graphics_data1_ = 0;
  hold_ = false;
  text_visible_ = true;
  raster_shift_ = 0;
  read_index_ = 0;
  write_index_ = 4;
  output_ = {};
}

void Saa5050::end_of_line() {
  bg_ = 0;
  raster_ = static_cast<std::uint8_t>(raster_ + 2);
  if (raster_ >= 20) {
    raster_ = static_cast<std::uint8_t>(raster_ - 20);
    // the second line of a double-height row draws the glyphs' lower half
    raster_offset_ = any_double_height_ && raster_offset_ == 0 ? 20 : 0;
    any_double_height_ = false;
  }
}

void Saa5050::vsync() {
  raster_ = 0;
  frame_ = static_cast<std::uint8_t>((frame_ + 1) % kFlashCycleFrames);
  frame_flash_visible_ = frame_ >= kFlashOffFrames;
  any_double_height_ = false;
  raster_offset_ = 0;
}

void Saa5050::sync_state(emu::StateArchive& ar) {
  ar.section("SAA5050", 1, [&] {
    ar.sync("raster", raster_);
    ar.sync("frame", frame_);
    for (auto& o : output_) {
      ar.sync("fg", o.fg);
      ar.sync("bg", o.bg);
      ar.sync("data0", o.data0);
      ar.sync("data1", o.data1);
    }
    ar.sync("write_index", write_index_);
    ar.sync("read_index", read_index_);
    ar.sync("charset", charset_);
    ar.sync("graphics_charset", graphics_charset_);
    ar.sync("fg", fg_);
    ar.sync("bg", bg_);
    ar.sync("last_graphics_data0", last_graphics_data0_);
    ar.sync("last_graphics_data1", last_graphics_data1_);
    ar.sync("raster_shift", raster_shift_);
    ar.sync("raster_offset", raster_offset_);
    ar.sync("any_double_height", any_double_height_);
    ar.sync("conceal", conceal_);
    ar.sync("hold", hold_);
    ar.sync("text_visible", text_visible_);
    ar.sync("frame_flash_visible", frame_flash_visible_);
  });
}

} // namespace vitrine::devices
