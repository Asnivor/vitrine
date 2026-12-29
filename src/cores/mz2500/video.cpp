// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0
//               src/mame/sharp/mz2500.cpp (the text, PCG and graphics drawing and the palette registers)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/mz2500/video.h"

#include <algorithm>

namespace vitrine::cores::mz2500 {
namespace {
constexpr int kWidth = 640;
constexpr int kHeight = 400;
// The palette indices MAME's mz2500 uses: 0-7 paper/black, 8-15 the PCG 8 colours, 16-31 the 16-colour
// palette chosen by the OPN's palette bit, and 0x100-0x1ff the 256-colour graphics palette.
constexpr int kPcgPen = 8;
constexpr int kCg16Pen = 0x10;
constexpr int kCg256Pen = 0x100;
constexpr int kPalette4096Pen = 0x10;
// Attribute bits: [1] bits 3-5 graphics select and colour, bits 6-7 reverse; [2] bits 6-7 the kanji bank.
constexpr int kAttrColourMask = 0x07;
constexpr int kAttrReverse = 0x40;
constexpr int kGfxSelectMask = 0x38;
constexpr int kBankSelectMask = 0xC0;
constexpr int kBankTileMask = 0x3F;
constexpr int kPcg8Select = 0x08;
constexpr int kKanji8Select = 0x80;
constexpr int kKanji8UpperSelect = 0xC0;
constexpr int kCgMode = 0x0e;
constexpr int kCgLayer2 = 0x80;
constexpr int kCgMask = 0x18;
} // namespace

Video::Video() { reset(); }

std::uint8_t Video::pal3bit(int value) {
  value &= 7;
  return static_cast<std::uint8_t>((value << 5) | (value << 2) | (value >> 1));
}

std::uint8_t Video::pal4bit(int value) {
  value &= 15;
  return static_cast<std::uint8_t>((value << 4) | value);
}

int Video::palette_256_param(int index, int param) {
  switch (param & 3) {
  case 0:
    return (index & 0x80) != 0 ? 1 : 0;
  case 1:
    return (index & 0x08) != 0 ? 1 : 0;
  case 2:
    return 1;
  default:
    return 0;
  }
}

void Video::init_palette() {
  palette_.fill(0xFF000000u);
  // The eight PCG colours: B at bit 0, R at bit 1, G at bit 2.
  for (int i = 0; i < 8; ++i) {
    const int r = ((i & 2) != 0) ? 0xFF : 0;
    const int g = ((i & 4) != 0) ? 0xFF : 0;
    const int b = ((i & 1) != 0) ? 0xFF : 0;
    palette_[static_cast<std::size_t>(kPcgPen + i)] = rgb(r, g, b);
  }
  // The default 256-colour palette: three-bit components with bit 0 taken from the index's top bit.
  for (int i = 0; i < 0x100; ++i) {
    const int b = (palette_256_param(i, 0) ? 1 : 0) | ((i & 0x01) != 0 ? 2 : 0) | ((i & 0x10) != 0 ? 4 : 0);
    const int r = (palette_256_param(i, 0) ? 1 : 0) | ((i & 0x02) != 0 ? 2 : 0) | ((i & 0x20) != 0 ? 4 : 0);
    const int g = (palette_256_param(i, 0) ? 1 : 0) | ((i & 0x04) != 0 ? 2 : 0) | ((i & 0x40) != 0 ? 4 : 0);
    palette_[static_cast<std::size_t>(kCg256Pen + i)] = rgb(pal3bit(r), pal3bit(g), pal3bit(b));
  }
}

void Video::reset() {
  tvram_.fill(0);
  cgram_.fill(0);
  pcg_.fill(0);
  text_reg_.fill(0);
  cg_reg_.fill(0);
  cg_latch_.fill(0);
  clut16_.fill(0);
  clut256_.fill(0);
  text_reg_index_ = cg_reg_index_ = 0;
  cg_mask_ = font_reg_ = cg_clear_flag_ = 0;
  text_columns_ = false;
  palette_select_ = false;
  palette4096_.fill({});
  init_palette();
  reconfigure();
  // MAME's m_screen->set_raw gives the screen a 640 by 200 visible area before the CRTC registers are
  // programmed (the driver calls configure() only when they are written).
  scr_x_size_ = 640;
  scr_y_size_ = 200;
}

void Video::set_text_columns(bool wide) {
  if (text_columns_ == wide) {
    return;
  }
  text_columns_ = wide;
  reconfigure();
}

void Video::set_palette_256(int data) {
  const int b_param = data & 0x03;
  const int r_param = (data & 0x0C) >> 2;
  const int g_param = (data & 0x30) >> 4;
  for (int i = 0; i < 0x100; ++i) {
    const int b = (palette_256_param(i, b_param) ? 1 : 0) | ((i & 0x01) != 0 ? 2 : 0) | ((i & 0x10) != 0 ? 4 : 0);
    const int r = (palette_256_param(i, r_param) ? 1 : 0) | ((i & 0x02) != 0 ? 2 : 0) | ((i & 0x20) != 0 ? 4 : 0);
    const int g = (palette_256_param(i, g_param) ? 1 : 0) | ((i & 0x04) != 0 ? 2 : 0) | ((i & 0x40) != 0 ? 4 : 0);
    palette_[static_cast<std::size_t>(kCg256Pen + i)] = rgb(pal3bit(r), pal3bit(g), pal3bit(b));
  }
}

void Video::text_crtc_write(int offset, std::uint8_t value) {
  switch (offset & 3) {
  case 0:
    text_reg_index_ = value;
    break;
  case 1:
    text_reg_[text_reg_index_] = value;
    reconfigure();
    if (text_reg_index_ == 0x0a) {
      set_palette_256(value);
    }
    if (text_reg_index_ >= 0x80 && text_reg_index_ <= 0x8f) {
      // The 16 CLUT registers: bits 0-3 pick a palette entry's high nibble, bit 4 its layer priority.
      const int slot = text_reg_index_ & 0x0f;
      clut16_[static_cast<std::size_t>(slot)] = value & 0x1f;
      for (int i = 0; i < 0x10; ++i) {
        clut256_[static_cast<std::size_t>(slot | (i << 4))] =
            static_cast<std::uint16_t>(((static_cast<int>(value) & 0x1f) << 4) | i);
      }
    }
    break;
  case 2:
    cg_mask_ = value;
    break;
  default:
    font_reg_ = value & 1;
    reconfigure();
    break;
  }
}

void Video::cg_data_write(std::uint8_t value) {
  const int index = cg_reg_index_ & 0x1f;
  cg_reg_[static_cast<std::size_t>(index)] = value;
  if (index == 0x08) {
    cg_reg_[0x09] = 0; // writing the vertical start low register clears its high bit
  }
  if (index == 0x0a) {
    cg_reg_[0x0b] = 0; // and the vertical end low register
  }
  if (index == 0x05 && (cg_reg_[0x05] & 0xC0) == 0x80) {
    // Clear-bitmap-buffer command: zero the planes selected by bits 0-3 of the layer selected by mode bit 7.
    const int layer_bank = (cg_reg_[kCgMode] & kCgLayer2) != 0 ? 0x10000 : 0;
    for (int plane = 0; plane < 4; ++plane) {
      if ((cg_reg_[0x05] & (1 << plane)) == 0) {
        continue;
      }
      const int base = plane * 0x4000 + layer_bank;
      std::fill_n(cgram_.begin() + base, 0x4000, std::uint8_t{0});
    }
    cg_clear_flag_ = 1;
  }
  reconfigure();
  if ((cg_reg_index_ & 0x80) != 0) {
    // Auto-increment the low two bits of the register address.
    cg_reg_index_ = static_cast<std::uint8_t>((cg_reg_index_ & 0xFC) | ((cg_reg_index_ + 1) & 0x03));
  }
}

std::uint8_t Video::cg_latch_compare() const {
  const int compare = cg_reg_[0x07] & 0x0f;
  std::uint8_t result = 0;
  for (int bit = 1; bit < 0x100; bit <<= 1) {
    const int value = ((cg_latch_[0] & bit) != 0 ? 1 : 0) | ((cg_latch_[1] & bit) != 0 ? 2 : 0) |
                      ((cg_latch_[2] & bit) != 0 ? 4 : 0) | ((cg_latch_[3] & bit) != 0 ? 8 : 0);
    if (value == compare) {
      result |= static_cast<std::uint8_t>(bit);
    }
  }
  return result;
}

std::uint8_t Video::cg_latch_read(int line, bool vblank) const {
  switch (line & 3) {
  case 0:
    return (cg_reg_[0x07] & 0x10) != 0 ? cg_latch_compare() : cg_latch_[0];
  case 1:
    if ((cg_reg_[0x07] & 0x10) != 0) {
      // Compare mode: the vertical blank flag and the clear-buffer-done flag.
      return vblank ? 0x00 : static_cast<std::uint8_t>(0x80 | cg_clear_flag_);
    }
    return cg_latch_[1];
  case 2:
    return cg_latch_[2];
  default:
    return cg_latch_[3];
  }
}

std::uint8_t Video::rmw_read(int offset) const {
  if (cg_reg_[kCgMode] == 0x03) {
    return 0xFF;
  }
  cg_latch_[0] = cgram_read(offset + 0x0000); // B
  cg_latch_[1] = cgram_read(offset + 0x4000); // R
  cg_latch_[2] = cgram_read(offset + 0x8000); // G
  cg_latch_[3] = cgram_read(offset + 0xc000); // I
  const int plane = cg_reg_[0x07] & 3;
  if ((cg_reg_[0x07] & 0x10) != 0) {
    return cg_latch_compare();
  }
  return cg_latch_[static_cast<std::size_t>(plane)];
}

void Video::rmw_write(int offset, std::uint8_t value) {
  if (cg_reg_[kCgMode] == 0x03) {
    return;
  }
  const int mode = cg_reg_[0x05] & 0xc0;
  if (mode == 0x00) { // Replace
    for (int plane = 0; plane < 4; ++plane) {
      if ((cg_reg_[0x05] & (1 << plane)) == 0) {
        continue;
      }
      auto& target = cgram_[static_cast<std::size_t>((offset + plane * 0x4000) & 0x1FFFF)];
      target &= static_cast<std::uint8_t>(~cg_reg_[0x06]);
      if ((cg_reg_[0x04] & (1 << plane)) != 0) {
        target |= static_cast<std::uint8_t>(value & cg_reg_[plane] & cg_reg_[0x06]);
      }
    }
  } else if (mode == 0x40) { // Pset
    for (int plane = 0; plane < 4; ++plane) {
      if ((cg_reg_[0x05] & (1 << plane)) == 0) {
        continue;
      }
      auto& target = cgram_[static_cast<std::size_t>((offset + plane * 0x4000) & 0x1FFFF)];
      target &= static_cast<std::uint8_t>(~value);
      if ((cg_reg_[0x04] & (1 << plane)) != 0) {
        target |= static_cast<std::uint8_t>(value & cg_reg_[plane]);
      }
    }
  }
}

void Video::palette_4096_write(int index, std::uint8_t value) {
  const int pal_index = index & 0xff;
  const int pal_entry = (pal_index & 0x1e) >> 1;
  auto& entry = palette4096_[static_cast<std::size_t>(pal_entry)];
  if ((pal_index & 1) != 0) {
    entry.g = value & 0x0f;
  } else {
    entry.r = static_cast<std::uint8_t>((value & 0xf0) >> 4);
    entry.b = static_cast<std::uint8_t>(value & 0x0f);
  }
  palette_[static_cast<std::size_t>(pal_entry + kPalette4096Pen)] =
      rgb(pal4bit(entry.r), pal4bit(entry.g), pal4bit(entry.b));
}

void Video::reconfigure() {
  const bool cg_mode = (cg_reg_[kCgMode] & 0x1f) == 0x03;
  const bool wide_cg = (cg_reg_[kCgMode] & 0x1f) == 0x17 || cg_mode;
  scr_x_size_ = (wide_cg || text_columns_) ? 640 : 320;
  scr_y_size_ = cg_mode ? 400 : (font_reg_ != 0 ? 200 : 400);
  cg_vs_ = cg_reg_[0x08] | ((cg_reg_[0x09] & 1) << 8);
  cg_ve_ = cg_reg_[0x0a] | ((cg_reg_[0x0b] & 1) << 8);
  cg_hs_ = (cg_reg_[0x0c] & 0x7f) * 8;
  cg_he_ = (cg_reg_[0x0d] & 0x7f) * 8;
  if (scr_x_size_ == 320) {
    cg_hs_ /= 2;
    cg_he_ /= 2;
  }
  monitor_type_ = (text_reg_[0x0f] & 0x08) >> 3;
  int x_offset = 0;
  switch ((monitor_type_ | (text_columns_ ? 2 : 0)) & 3) {
  case 0:
    x_offset = 64;
    break;
  case 1:
    x_offset = 80;
    break;
  case 2:
    x_offset = 72;
    break;
  default:
    x_offset = 88;
    break;
  }
  const int y_offset = monitor_type_ != 0 ? 76 : 34;
  tv_hs_ = ((text_reg_[0x07] & 0x7f) * 8) - x_offset;
  tv_he_ = ((text_reg_[0x08] & 0x7f) * 8) - x_offset;
  tv_vs_ = text_reg_[0x03] * 2 - y_offset;
  tv_ve_ = text_reg_[0x05] * 2 - y_offset;
  if (scr_x_size_ == 320) {
    tv_hs_ /= 2;
    tv_he_ /= 2;
  }
  if (scr_y_size_ == 200) {
    tv_vs_ /= 2;
    tv_ve_ /= 2;
  }
}

std::uint8_t Video::gfx_byte(bool kanji, int address, std::span<const std::uint8_t> kanji_rom) const {
  if (kanji) {
    if (address < 0 || address >= static_cast<int>(kanji_rom.size())) {
      return 0xff;
    }
    return kanji_rom[static_cast<std::size_t>(address)];
  }
  // MAME reads m_pcg_ram bare; in the 16-line modes a tile at the top of the 8 KiB RAM reads a few bytes
  // past its end, which the 8 KiB PCG address space wraps (as the hardware's decode does).
  return pcg_[static_cast<std::size_t>(address) & 0x1FFF];
}

void Video::draw_pixel(int x, int y, std::uint16_t pen, bool double_width, bool double_height) {
  const auto put = [&](int px, int py) {
    if (px >= 0 && px < scr_x_size_ && py >= 0 && py < scr_y_size_) {
      pixels_[static_cast<std::size_t>(py) * kWidth + static_cast<std::size_t>(px)] = palette_[pen & 0x1ff];
    }
  };
  if (double_width && double_height) {
    put(x * 2, y * 2);
    put(x * 2 + 1, y * 2);
    put(x * 2, y * 2 + 1);
    put(x * 2 + 1, y * 2 + 1);
  } else if (double_width) {
    put(x * 2, y);
    put(x * 2 + 1, y);
  } else if (double_height) {
    put(x, y * 2);
    put(x, y * 2 + 1);
  } else {
    put(x, y);
  }
}

void Video::draw_80x25(std::uint16_t map_addr, std::span<const std::uint8_t> kanji) {
  const int y_step = font_reg_ != 0 ? 1 : 2;
  const int y_height = (text_reg_[0] & 0x10) != 0 ? 10 : 8;
  const int scroll_y = text_reg_[9] & 0x0f;
  int count = map_addr & 0x7ff;
  for (int y = 0; y < 26 * y_step; y += y_step) {
    for (int x = 0; x < 80; ++x) {
      const int tile = tvram_[static_cast<std::size_t>(count + 0x0000)] & 0xff;
      const int attr = tvram_[static_cast<std::size_t>(count + 0x0800)];
      const int tile_bank = tvram_[static_cast<std::size_t>(count + 0x1000)] & kBankTileMask;
      const int gfx_sel =
          (attr & kGfxSelectMask) | (tvram_[static_cast<std::size_t>(count + 0x1000)] & kBankSelectMask);
      const int colour = attr & kAttrColourMask;
      const int reverse = (attr & kAttrReverse) >> 6;
      for (int yi = 0; yi < 8 * y_step; ++yi) {
        for (int xi = 0; xi < 8; ++xi) {
          const int res_x = x * 8 + xi;
          const int res_y = y * y_height + yi - scroll_y;
          if (res_x < tv_hs_ || res_x >= tv_he_ || res_y < tv_vs_ || res_y >= tv_ve_) {
            continue;
          }
          int pen = 0;
          if ((gfx_sel & kPcg8Select) != 0) {
            const int address = tile * 8 + yi;
            const int green = (gfx_byte(false, address + 0x1800, kanji) >> (7 - xi)) & 1;
            const int red = (gfx_byte(false, address + 0x1000, kanji) >> (7 - xi)) & 1;
            const int blue = (gfx_byte(false, address + 0x0800, kanji) >> (7 - xi)) & 1;
            pen = (green != 0 ? 12 : 0) | (red != 0 ? 10 : 0) | (blue != 0 ? 9 : 0);
          } else {
            bool is_kanji = false;
            int kanji_tile = tile;
            if (gfx_sel == kKanji8Select) {
              is_kanji = true;
              kanji_tile |= tile_bank << 8;
              if (y_step == 2) {
                kanji_tile &= 0x3ffe;
              }
            } else if (gfx_sel == kKanji8UpperSelect) {
              is_kanji = true;
              kanji_tile |= tile_bank << 8;
              if (y_step == 2) {
                kanji_tile &= 0x3ffe;
              }
              kanji_tile |= 0x4000;
            }
            const int address = kanji_tile * 8 + yi + (is_kanji ? 0 : ((gfx_sel & 0x30) << 7));
            const int bit = ((gfx_byte(is_kanji, address, kanji) >> (7 - xi)) & 1) ^ reverse;
            pen = bit != 0 ? colour + kPcgPen : 0;
          }
          if (pen != 0 && res_y >= 0 && res_y < 200 * y_step) {
            draw_pixel(res_x, res_y, static_cast<std::uint16_t>(pen + (palette_select_ ? 0 : 0x10)), false, false);
          }
        }
      }
      count = (count + 1) & 0x7ff;
    }
  }
}

void Video::draw_40x25(int plane, std::uint16_t map_addr, std::span<const std::uint8_t> kanji) {
  const int y_step = font_reg_ != 0 ? 1 : 2;
  const int y_height = (text_reg_[0] & 0x10) != 0 ? 10 : 8;
  const int scroll_y = text_reg_[9] & 0x0f;
  int count = (plane * 0x400 + map_addr) & 0x7ff;
  const bool double_width = scr_x_size_ == 640;
  for (int y = 0; y < 26 * y_step; y += y_step) {
    for (int x = 0; x < 40; ++x) {
      const int tile = tvram_[static_cast<std::size_t>(count + 0x0000)] & 0xff;
      const int attr = tvram_[static_cast<std::size_t>(count + 0x0800)];
      const int tile_bank = tvram_[static_cast<std::size_t>(count + 0x1000)] & kBankTileMask;
      const int gfx_sel =
          (attr & kGfxSelectMask) | (tvram_[static_cast<std::size_t>(count + 0x1000)] & kBankSelectMask);
      const int colour = attr & kAttrColourMask;
      const int reverse = (attr & kAttrReverse) >> 6;
      for (int yi = 0; yi < 8 * y_step; ++yi) {
        for (int xi = 0; xi < 8; ++xi) {
          const int res_x = x * 8 + xi;
          const int res_y = y * y_height + yi - scroll_y;
          if (res_x < tv_hs_ || res_x >= tv_he_ || res_y < tv_vs_ || res_y >= tv_ve_) {
            continue;
          }
          int pen = 0;
          if ((gfx_sel & kPcg8Select) != 0) {
            const int address = tile * 8 + yi;
            const int green = (gfx_byte(false, address + 0x1800, kanji) >> (7 - xi)) & 1;
            const int red = (gfx_byte(false, address + 0x1000, kanji) >> (7 - xi)) & 1;
            const int blue = (gfx_byte(false, address + 0x0800, kanji) >> (7 - xi)) & 1;
            pen = (green != 0 ? 12 : 0) | (red != 0 ? 10 : 0) | (blue != 0 ? 9 : 0);
          } else {
            bool is_kanji = false;
            int kanji_tile = tile;
            if (gfx_sel == kKanji8Select) {
              is_kanji = true;
              kanji_tile |= tile_bank << 8;
              if (y_step == 2) {
                kanji_tile &= 0x3ffe;
              }
            } else if (gfx_sel == kKanji8UpperSelect) {
              is_kanji = true;
              kanji_tile |= tile_bank << 8;
              if (y_step == 2) {
                kanji_tile &= 0x3ffe;
              }
              kanji_tile |= 0x4000;
            }
            const int address = kanji_tile * 8 + yi + (is_kanji ? 0 : ((gfx_sel & 0x30) << 7));
            const int bit = ((gfx_byte(is_kanji, address, kanji) >> (7 - xi)) & 1) ^ reverse;
            pen = bit != 0 ? colour + kPcgPen : 0;
          }
          if (pen != 0 && res_y >= 0 && res_y < 200 * y_step) {
            draw_pixel(res_x, res_y, static_cast<std::uint16_t>(pen + (palette_select_ ? 0 : 0x10)), double_width,
                       false);
          }
        }
      }
      count = (count + 1) & 0x7ff;
    }
  }
}

void Video::draw_cg4_screen(int) {
  int count = 0;
  for (int y = 0; y < 400; ++y) {
    for (int x = 0; x < 640; x += 8) {
      for (int xi = 0; xi < 8; ++xi) {
        const int blue = (cgram_read(count + 0x00000) >> xi) & 1;
        const int red = (cgram_read(count + 0x0c000) >> xi) & 1;
        draw_pixel(x + xi, y, static_cast<std::uint16_t>((blue != 0 ? 7 : 0) | (red != 0 ? 7 : 0)), false, false);
      }
      ++count;
    }
  }
}

void Video::draw_cg16_screen(int plane, int x_size, int priority) {
  const int base_mask = x_size == 640 ? 0x3f : 0x1f;
  std::uint32_t count = cg_reg_[0x10] | ((cg_reg_[0x11] & base_mask) << 8);
  const std::uint32_t wa_reg = cg_reg_[0x12] | ((cg_reg_[0x13] & base_mask) << 8);
  const int scroll_x = cg_reg_[0x0f] & 0x0f;
  const bool double_height = font_reg_ == 0;
  const int pen_mask = (cg_reg_[kCgMask] >> ((plane & 1) * 4)) & 0x0f;
  const int base_offset = ((plane & 1) * 0x2000) + (((plane & 2) >> 1) * 0x10000);
  for (int y = 0; y < 200; ++y) {
    for (int x = 0; x < x_size; x += 8) {
      for (int xi = 0; xi < 8; ++xi) {
        const int res_x = x + xi + scroll_x;
        const int res_y = y;
        if (res_x < cg_hs_ || res_x >= cg_he_ || res_y < cg_vs_ || res_y >= cg_ve_) {
          continue;
        }
        const std::uint32_t address = count + static_cast<std::uint32_t>(base_offset);
        const int blue = ((cgram_read(static_cast<int>(address + 0x0000)) >> xi) & 1) != 0 ? (pen_mask & 0x01) : 0;
        const int red = ((cgram_read(static_cast<int>(address + 0x4000)) >> xi) & 1) != 0 ? (pen_mask & 0x02) : 0;
        const int green = ((cgram_read(static_cast<int>(address + 0x8000)) >> xi) & 1) != 0 ? (pen_mask & 0x04) : 0;
        const int intensity = ((cgram_read(static_cast<int>(address + 0xc000)) >> xi) & 1) != 0 ? (pen_mask & 0x08) : 0;
        const int pen = blue | red | green | intensity;
        if (priority == ((clut16_[static_cast<std::size_t>(pen)] & 0x10) >> 4) &&
            clut16_[static_cast<std::size_t>(pen)] != 0x00 && pen_mask != 0) {
          draw_pixel(res_x, res_y,
                     static_cast<std::uint16_t>((clut16_[static_cast<std::size_t>(pen)] & 0x0f) + kCg16Pen),
                     x_size == 320 && scr_x_size_ == 640, double_height);
        }
      }
      ++count;
      count &= static_cast<std::uint32_t>((base_mask << 8) | 0xff);
      if (count > wa_reg) {
        count = 0;
      }
    }
  }
}

void Video::draw_cg256_screen(int plane, int priority) {
  constexpr int base_mask = 0x3f;
  std::uint32_t count = cg_reg_[0x10] | ((cg_reg_[0x11] & base_mask) << 8);
  const std::uint32_t wa_reg = cg_reg_[0x12] | ((cg_reg_[0x13] & base_mask) << 8);
  const int scroll_x = cg_reg_[0x0f] & 0x0f;
  const bool double_height = font_reg_ == 0;
  const int layer = ((plane & 2) >> 1) * 0x10000;
  const int mask = cg_reg_[kCgMask];
  for (int y = 0; y < 200; ++y) {
    for (int x = 0; x < 320; x += 8) {
      for (int xi = 0; xi < 8; ++xi) {
        const int res_x = x + xi + scroll_x;
        const int res_y = y;
        if (res_x < cg_hs_ || res_x >= cg_he_ || res_y < cg_vs_ || res_y >= cg_ve_) {
          continue;
        }
        const int base = static_cast<int>(count) + layer;
        int pen = 0;
        if (((cgram_read(base + 0x0000) >> xi) & 1) != 0) {
          pen |= mask & 0x01; // B0
        }
        if (((cgram_read(base + 0x2000) >> xi) & 1) != 0) {
          pen |= mask & 0x10; // B1
        }
        if (((cgram_read(base + 0x4000) >> xi) & 1) != 0) {
          pen |= mask & 0x02; // R0
        }
        if (((cgram_read(base + 0x6000) >> xi) & 1) != 0) {
          pen |= mask & 0x20; // R1
        }
        if (((cgram_read(base + 0x8000) >> xi) & 1) != 0) {
          pen |= mask & 0x04; // G0
        }
        if (((cgram_read(base + 0xa000) >> xi) & 1) != 0) {
          pen |= mask & 0x40; // G1
        }
        if (((cgram_read(base + 0xc000) >> xi) & 1) != 0) {
          pen |= mask & 0x08; // I0
        }
        if (((cgram_read(base + 0xe000) >> xi) & 1) != 0) {
          pen |= mask & 0x80; // I1
        }
        const auto entry = clut256_[static_cast<std::size_t>(pen)];
        if (priority == ((entry & 0x100) >> 8)) {
          draw_pixel(res_x, res_y, static_cast<std::uint16_t>((entry & 0xff) + kCg256Pen), scr_x_size_ == 640,
                     double_height);
        }
      }
      ++count;
      count &= static_cast<std::uint32_t>((base_mask << 8) | 0xff);
      if (count > wa_reg) {
        count = 0;
      }
    }
  }
}

void Video::draw_tv_screen(std::span<const std::uint8_t> kanji) {
  const int base_addr = text_reg_[1] | ((text_reg_[2] & 0x07) << 8);
  if (text_columns_) {
    draw_80x25(static_cast<std::uint16_t>(base_addr), kanji);
  } else {
    switch ((text_reg_[0] >> 2) & 3) {
    case 0:
    case 1:
      draw_40x25(0, static_cast<std::uint16_t>(base_addr), kanji);
      break;
    case 2:
      draw_40x25(1, static_cast<std::uint16_t>(base_addr), kanji);
      break;
    default:
      draw_40x25(1, static_cast<std::uint16_t>(base_addr), kanji);
      draw_40x25(0, static_cast<std::uint16_t>(base_addr), kanji);
      break;
    }
  }
}

void Video::draw_cg_screen(int priority, std::span<const std::uint8_t> kanji) {
  switch (cg_reg_[kCgMode]) {
  case 0x00:
    break;
  case 0x03:
    draw_cg4_screen(priority);
    break;
  case 0x14:
    draw_cg16_screen(0, 320, priority);
    draw_cg16_screen(1, 320, priority);
    break;
  case 0x15:
    draw_cg16_screen(1, 320, priority);
    draw_cg16_screen(0, 320, priority);
    break;
  case 0x17:
    draw_cg16_screen(0, 640, priority);
    break;
  case 0x1d:
    draw_cg256_screen(0, priority);
    break;
  case 0x97:
    draw_cg16_screen(2, 640, priority);
    break;
  default:
    break;
  }
  (void)kanji;
}

void Video::render(std::span<const std::uint8_t> kanji, bool display_on) {
  const int width = scr_x_size_;
  const int height = scr_y_size_;
  for (int y = 0; y < height; ++y) {
    std::fill_n(pixels_.begin() + static_cast<std::ptrdiff_t>(y) * kWidth, width, palette_[0]);
  }
  if (!display_on) {
    return;
  }
  draw_cg_screen(0, kanji);
  draw_tv_screen(kanji);
  draw_cg_screen(1, kanji);
}

emu::VideoView Video::view() const { return {pixels_.data(), scr_x_size_, scr_y_size_, kWidth, kWidth, 480, 1}; }

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("tvram", std::span(tvram_));
    archive.sync_array("cgram", std::span(cgram_));
    archive.sync_array("pcg", std::span(pcg_));
    archive.sync_array("text_reg", std::span(text_reg_));
    archive.sync_array("cg_reg", std::span(cg_reg_));
    archive.sync_array("cg_latch", std::span(cg_latch_));
    archive.sync_array("clut16", std::span(clut16_));
    archive.sync_array("clut256", std::span(clut256_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("text_reg_index", text_reg_index_);
    archive.sync("cg_reg_index", cg_reg_index_);
    archive.sync("cg_mask", cg_mask_);
    archive.sync("font_reg", font_reg_);
    archive.sync("cg_clear_flag", cg_clear_flag_);
    archive.sync("text_columns", text_columns_);
    archive.sync("palette_select", palette_select_);
    archive.sync("scr_x_size", scr_x_size_);
    archive.sync("scr_y_size", scr_y_size_);
    archive.sync("cg_vs", cg_vs_);
    archive.sync("cg_ve", cg_ve_);
    archive.sync("cg_hs", cg_hs_);
    archive.sync("cg_he", cg_he_);
    archive.sync("tv_vs", tv_vs_);
    archive.sync("tv_ve", tv_ve_);
    archive.sync("tv_hs", tv_hs_);
    archive.sync("tv_he", tv_he_);
    archive.sync("monitor_type", monitor_type_);
    for (std::size_t i = 0; i < palette4096_.size(); ++i) {
      archive.sync("palette4096_r" + std::to_string(i), palette4096_[i].r);
      archive.sync("palette4096_g" + std::to_string(i), palette4096_[i].g);
      archive.sync("palette4096_b" + std::to_string(i), palette4096_[i].b);
    }
  });
}
} // namespace vitrine::cores::mz2500
