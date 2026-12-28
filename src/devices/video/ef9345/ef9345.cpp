// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Daniel Coulom, Sandro Ronco
// Derived from: MAME @ db241df3f0 src/devices/video/ef9345.cpp and ef9345.h (the EF9345/TS9347 video controller)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/ef9345/ef9345.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace vitrine::devices {

namespace {

// Bits of the pattern register (PAT).
constexpr std::uint8_t kPatTopBulk = 0x01;      // display the upper part
constexpr std::uint8_t kPatBottomBulk = 0x02;   // display the lower part
constexpr std::uint8_t kPatLowerBulk = 0x04;    // vblank gating's lower bulk enable
constexpr std::uint8_t kPatFlash = 0x40;
constexpr std::uint8_t kPatConceal = 0x08;

// Bits of the status register.
constexpr std::uint8_t kStatusBusy = 0x80;
constexpr std::uint8_t kStatusVSync = 0x04;
constexpr std::uint8_t kStatusLineX = 0x10;  // S4 (LXa)
constexpr std::uint8_t kStatusLineY = 0x20;  // S5 (LXm)

constexpr std::uint8_t bitswap2(std::uint8_t value, int high, int low) {
  return static_cast<std::uint8_t>(((value >> high) & 1) | (((value >> low) & 1) << 1));
}

constexpr std::uint8_t bitswap3(std::uint8_t value, int bit2, int bit1, int bit0) {
  return static_cast<std::uint8_t>(((value >> bit2) & 1) | (((value >> bit1) & 1) << 1) |
                                   (((value >> bit0) & 1) << 2));
}

} // namespace

std::array<std::uint32_t, 8> Ef9345::default_palette() {
  return {0xFF000000u, 0xFF0000FFu, 0xFF00FF00u, 0xFF00FFFFu,
          0xFFFF0000u, 0xFFFF00FFu, 0xFFFFFF00u, 0xFFFFFFFFu};
}

Ef9345::Ef9345(std::span<const std::uint8_t> charset, std::int64_t ticks_per_second, Variant variant,
               int screen_height)
    : charset_(charset.begin(), charset.end()), video_ram_(0x4000, 0), palette_(default_palette()),
      variant_(variant), screen_height_(screen_height), ticks_per_second_(ticks_per_second) {
  if (charset_.size() < 0x2000) {
    throw std::invalid_argument("Ef9345: the character ROM is smaller than 8K");
  }
  if (screen_height_ <= 0 || screen_height_ > kMaxHeight) {
    throw std::invalid_argument("Ef9345: screen height out of range");
  }
  screen_.assign(static_cast<std::size_t>(kMaxWidth) * static_cast<std::size_t>(screen_height_), 0);
  accented_chars_.assign(0x2000, 0);
  initialise_accented_chars();
  reset(0);
}

std::int64_t Ef9345::ticks_of_ns(std::int64_t ns) const {
  return (ns * ticks_per_second_ + 500'000'000) / 1'000'000'000;
}

void Ef9345::sync_timers(std::int64_t now) {
  now_cache_ = now;
  if (busy_ && !busy_forever_ && now >= busy_until_) {
    busy_ = false;
  }
  const std::int64_t half_second = ticks_of_ns(kHalfSecondNs);
  if (half_second > 0) {
    while (now >= blink_next_) {
      blink_phase_ = static_cast<std::uint8_t>((blink_phase_ + 3) & 0x03);
      blink_next_ += half_second;
    }
  }
}

void Ef9345::set_busy(std::int64_t now, std::int64_t ns) {
  busy_ = true;
  if (ns < 0) {
    // MAME resets the busy timer here: the flag stays set until another command sets it again.
    busy_forever_ = true;
    busy_until_ = now;
  } else {
    busy_forever_ = false;
    busy_until_ = now + ticks_of_ns(ns);
  }
}

void Ef9345::reset(std::int64_t now) {
  tgs_ = 0;
  mat_ = 0;
  pat_ = 0;
  dor_ = 0;
  ror_ = 0;
  state_ = 0;
  busy_ = false;
  busy_forever_ = false;
  busy_until_ = 0;
  block_ = 0;
  blink_phase_ = 0;
  blink_next_ = now + ticks_of_ns(kHalfSecondNs);
  now_cache_ = now;
  latch_c0_ = 0;
  latch_m_ = 0;
  latch_i_ = 0;
  latch_u_ = 0;
  char_mode_ = CharMode::Mode24x40;
  last_dial_.fill(0);
  registers_.fill(0);
  border_.fill(0);
  ram_base_.fill(0);
  screen_.assign(static_cast<std::size_t>(kMaxWidth) * static_cast<std::size_t>(screen_height_), 0);
  set_video_mode();
}

void Ef9345::power_on(std::int64_t now) {
  std::fill(video_ram_.begin(), video_ram_.end(), std::uint8_t{0});
  reset(now);
}

void Ef9345::initialise_accented_chars() {
  for (std::uint16_t set = 0; set < 0x10; ++set) {
    for (std::uint16_t i = 0; i < 0x200; ++i) {
      accented_chars_[(set << 9) + i] = charset_[0x0600 + i];
    }
  }
  for (std::uint16_t base = 0; base < 0x200; base += 0x40) {
    for (std::uint16_t i = 0; i < 4; ++i) {
      accented_chars_[0x0200 + base + i + 4] |= 0x1c;  // tilde
      accented_chars_[0x0400 + base + i + 4] |= 0x10;  // acute
      accented_chars_[0x0400 + base + i + 8] |= 0x08;  // acute
      accented_chars_[0x0600 + base + i + 4] |= 0x04;  // grave
      accented_chars_[0x0600 + base + i + 8] |= 0x08;  // grave

      accented_chars_[0x0a00 + base + i + 4] |= 0x1c;  // tilde
      accented_chars_[0x0c00 + base + i + 4] |= 0x10;  // acute
      accented_chars_[0x0c00 + base + i + 8] |= 0x08;  // acute
      accented_chars_[0x0e00 + base + i + 4] |= 0x04;  // grave
      accented_chars_[0x0e00 + base + i + 8] |= 0x08;  // grave

      accented_chars_[0x1200 + base + i + 4] |= 0x08;   // point
      accented_chars_[0x1400 + base + i + 4] |= 0x14;   // trema
      accented_chars_[0x1600 + base + i + 32] |= 0x08;  // cedilla
      accented_chars_[0x1600 + base + i + 36] |= 0x04;  // cedilla

      accented_chars_[0x1a00 + base + i + 4] |= 0x08;   // point
      accented_chars_[0x1c00 + base + i + 4] |= 0x14;   // trema
      accented_chars_[0x1e00 + base + i + 32] |= 0x08;  // cedilla
      accented_chars_[0x1e00 + base + i + 36] |= 0x04;  // cedilla
    }
  }
}

void Ef9345::draw_char_40(const std::uint8_t* colours, std::uint16_t x, std::uint16_t y) {
  const int scan_xsize = std::min(screen_width_ - static_cast<int>(x) * 8, 8);
  const int scan_ysize = std::min(screen_height_ - static_cast<int>(y) * 10, 10);
  for (int i = 0; i < scan_ysize; ++i) {
    std::uint8_t* out = screen_.data() + static_cast<std::size_t>(y * 10 + i) * kMaxWidth + x * 8;
    for (int j = 0; j < scan_xsize; ++j) {
      out[j] = static_cast<std::uint8_t>(colours[8 * i + j] & 0x07);
    }
  }
}

void Ef9345::draw_char_80(const std::uint8_t* colours, std::uint16_t x, std::uint16_t y) {
  const int scan_xsize = std::min(screen_width_ - static_cast<int>(x) * 6, 6);
  const int scan_ysize = std::min(screen_height_ - static_cast<int>(y) * 10, 10);
  for (int i = 0; i < scan_ysize; ++i) {
    std::uint8_t* out = screen_.data() + static_cast<std::size_t>(y * 10 + i) * kMaxWidth + x * 6;
    for (int j = 0; j < scan_xsize; ++j) {
      out[j] = static_cast<std::uint8_t>(colours[6 * i + j] & 0x07);
    }
  }
}

Ef9345::CharMode Ef9345::parse_video_mode() const {
  if (variant_ == Variant::Ts9347) {
    switch (bitswap2(tgs_, 7, 6)) {
    case 0b00:
      return CharMode::Mode24x40;
    case 0b01:
      return CharMode::Mode16x40;
    case 0b11:
      return CharMode::Mode12x80;
    case 0b10:
      return CharMode::Mode8x80;
    default:
      return CharMode::Mode24x40;
    }
  }
  const std::uint8_t selector = static_cast<std::uint8_t>((((pat_ >> 7) & 1) << 2) | bitswap2(tgs_, 7, 6));
  switch (selector) {
  case 0b001:
    return CharMode::ModeVar40;
  case 0b100:
    return CharMode::Mode16x40;
  case 0b011:
    return CharMode::Mode12x80;
  case 0b010:
    return CharMode::Mode8x80;
  case 0b000:
  default:
    return CharMode::Mode24x40;
  }
}

void Ef9345::set_video_mode() {
  char_mode_ = parse_video_mode();
  screen_width_ = (char_mode_ == CharMode::Mode12x80 || char_mode_ == CharMode::Mode8x80) ? kWidth80 : kWidth40;

  // The border is the background colour (MAT bits 0-2).
  border_.fill(static_cast<std::uint8_t>(mat_ & 0x07));

  // The bases for the character sets kept in the video RAM (DOR bits 0-2 and 4-5).
  ram_base_[0] = static_cast<std::uint16_t>((dor_ & 0x07) << 11);
  ram_base_[1] = ram_base_[0];
  ram_base_[2] = static_cast<std::uint16_t>((dor_ & 0x30) << 8);
  ram_base_[3] = static_cast<std::uint16_t>(ram_base_[2] + 0x0800);

  // The address of the current memory block (ROR bits 4-6).
  block_ = static_cast<std::uint16_t>(
      0x0800 * ((((ror_ & 0xf0) >> 4) | ((ror_ & 0x40) >> 5) | ((ror_ & 0x20) >> 3)) & 0x0c));
}

std::uint8_t Ef9345::read_char(std::uint8_t index, std::uint16_t address) const {
  if (index < 0x04) {
    return charset_[std::min<std::size_t>(0x0800 * index + address, charset_.size() - 1)];
  }
  if (index < 0x08) {
    return accented_chars_[std::min<std::size_t>(0x0800 * (index & 3) + address, accented_chars_.size() - 1)];
  }
  if (index < 0x0c) {
    return video_ram_[(ram_base_[index - 8] + address) & (video_ram_.size() - 1)];
  }
  return video_ram_[address & (video_ram_.size() - 1)];
}

std::uint8_t Ef9345::get_dial(std::uint8_t x, std::uint8_t attribute) {
  if (x > 0 && last_dial_[x - 1] == 1) {  // top right
    last_dial_[x] = 2;
  } else if (x > 0 && last_dial_[x - 1] == 5) {  // half right
    last_dial_[x] = 10;
  } else if (last_dial_[x] == 1) {  // bottom left
    last_dial_[x] = 4;
  } else if (last_dial_[x] == 2) {  // bottom right
    last_dial_[x] = 8;
  } else if (last_dial_[x] == 3) {  // lower half
    last_dial_[x] = 12;
  } else if (attribute == 1) {  // left half
    last_dial_[x] = 5;
  } else if (attribute == 2) {  // half high
    last_dial_[x] = 3;
  } else if (attribute == 3) {  // top left
    last_dial_[x] = 1;
  } else {  // none
    last_dial_[x] = 0;
  }
  return last_dial_[x];
}

void Ef9345::zoom(std::uint8_t* pixels, std::uint16_t mode) {
  std::uint8_t i, j;
  if ((mode & 0x0a) == 0) {  // mode = 1, 4, 5 (left side)
    for (i = 0; i < 80; i += 8) {
      for (j = 7; j > 0; --j) {
        pixels[i + j] = pixels[i + j / 2];
      }
    }
  }
  if ((mode & 0x05) == 0) {  // mode = 2, 8, 10 (right side)
    for (i = 0; i < 80; i += 8) {
      for (j = 0; j < 7; ++j) {
        pixels[i + j] = pixels[i + 4 + j / 2];
      }
    }
  }
  if ((mode & 0x0c) == 0) {  // mode = 1, 2, 3 (top side)
    for (i = 0; i < 8; ++i) {
      for (j = 9; j > 0; --j) {
        pixels[i + 8 * j] = pixels[i + 8 * ((j - 1) / 2)];
      }
    }
  }
  if ((mode & 0x03) == 0) {  // mode = 4, 8, 12 (bottom side)
    for (i = 0; i < 8; ++i) {
      for (j = 0; j < 9; ++j) {
        pixels[i + 8 * j] = pixels[i + 32 + 8 * ((j + 1) / 2)];
      }
    }
  }
}

std::uint16_t Ef9345::index_block(std::uint16_t x, std::uint16_t y) const {
  std::uint16_t i = x;
  const std::uint16_t j = index_row(y);

  // The right side of a double-width character shares the left one's block.
  if ((tgs_ & 0x80) == 0 && x > 0) {
    if (last_dial_[x - 1] == 1) {
      --i;
    }
    if (last_dial_[x - 1] == 4) {
      --i;
    }
    if (last_dial_[x - 1] == 5) {
      --i;
    }
  }
  return static_cast<std::uint16_t>(0x40 * j + i);
}

std::uint16_t Ef9345::index_row(std::uint16_t y) const {
  std::uint16_t j;
  if (variant_ == Variant::Ts9347) {
    // On the TS9347 the service row is shown at the top or the bottom, always fetched from Y = 0.
    if ((tgs_ & 1) != 0) {
      j = (y == 24) ? 0 : static_cast<std::uint16_t>((ror_ & 0x1f) + y);
    } else {
      j = (y == 0) ? 0 : static_cast<std::uint16_t>((ror_ & 0x1f) + y - 1);
    }
  } else {
    // On the EF9345 the service row can be fetched from either Y = 0 or Y = 1 (TGS bit 5).
    j = (y == 0) ? static_cast<std::uint16_t>((tgs_ >> 5) & 1)
                 : static_cast<std::uint16_t>((ror_ & 0x1f) + y - 1);
  }
  return static_cast<std::uint16_t>(j > 31 ? j - 24 : j);
}

Ef9345::Colours Ef9345::make_colours(std::uint8_t background, std::uint8_t foreground, bool insert, bool flash,
                                     bool conceal, bool negative, bool cursor) {
  std::uint8_t complement_mask = 0;
  bool underline = false;

  if (negative) {
    std::swap(background, foreground);
  }

  if (cursor) {
    switch (mat_ & 0x70) {
    case 0x40:  // 00 = fixed complemented
      complement_mask = 0x7;
      break;
    case 0x50:  // 01 = fixed underlined
      underline = true;
      break;
    case 0x60:  // 10 = flash complemented
      if ((blink_phase_ & 0x1) != 0) {
        complement_mask = 0x7;
      }
      break;
    case 0x70:  // 11 = flash underlined
      if ((blink_phase_ & 0x1) != 0) {
        underline = true;
      }
      break;
    default:
      break;
    }
  }

  switch (pat_ & 0x30) {  // insert mode
  case 0x00:              // inlay
    if (insert) {
      background = 0;
      foreground = static_cast<std::uint8_t>((foreground ^ complement_mask) | 0x8);
    } else {
      background = 0;
      foreground = 0;
    }
    break;
  case 0x10:  // boxing
    if (insert) {
      background = static_cast<std::uint8_t>((background ^ complement_mask) | 0x8);
      foreground = static_cast<std::uint8_t>((foreground ^ complement_mask) | 0x8);
    } else {
      background = 0;
      foreground = 0;
    }
    break;
  case 0x20:  // character mark
    if (insert) {
      background = static_cast<std::uint8_t>((background ^ complement_mask) | 0x8);
      foreground = static_cast<std::uint8_t>((foreground ^ complement_mask) | 0x8);
    } else {
      background = static_cast<std::uint8_t>(background ^ complement_mask);
      foreground = static_cast<std::uint8_t>(foreground ^ complement_mask);
    }
    break;
  case 0x30:  // active area mark
    background = static_cast<std::uint8_t>((background ^ complement_mask) | 0x8);
    foreground = static_cast<std::uint8_t>((foreground ^ complement_mask) | 0x8);
    break;
  }

  // Flashing characters blink on the opposite phase if negative.
  const bool flash_now = flash && (pat_ & kPatFlash) != 0 && (negative == ((blink_phase_ & 0x2) != 0));
  const bool conceal_now = conceal && (pat_ & kPatConceal) != 0;
  if (flash_now || conceal_now) {
    foreground = background;  // foreground same as background
  }
  return {background, foreground, underline};
}

void Ef9345::bichrome40(std::uint8_t type, std::uint16_t address, std::uint8_t dial, std::uint16_t iblock,
                        std::uint16_t x, std::uint16_t y, std::uint8_t background, std::uint8_t foreground,
                        bool insert, bool flash, bool conceal, bool negative, bool underline) {
  std::uint16_t i;
  std::array<std::uint8_t, 80> pixels{};

  // Is the cursor on this character?
  i = static_cast<std::uint16_t>(registers_[6] & 0x1f);
  if (i < 8) {
    i &= 1;
  }
  if (dial > 0 && (dial & 0x05) == 0) {  // dial = 2, 8, 10 (right side)
    ++iblock;
  }
  const bool cursor = iblock == static_cast<std::uint16_t>(0x40 * i + (registers_[7] & 0x3f));

  const Colours colours = make_colours(background, foreground, insert, flash, conceal, negative, cursor);
  background = colours.background;
  foreground = colours.foreground;
  if ((type & 7) != 2 && (type & 7) != 3) {  // no underline cursor if semi-graphics
    underline = underline || colours.underline;
  }

  // Generate the pixel table.
  for (i = 0; i < 40; i += 4) {
    const std::uint8_t ch = read_char(type, static_cast<std::uint16_t>(address + i));
    for (std::uint8_t bit = 0; bit < 8; ++bit) {
      pixels[i * 2 + bit] = ((ch & (1 << bit)) != 0) ? foreground : background;
    }
  }

  // Draw the underline.
  if (underline) {
    std::memset(&pixels[72], foreground, 8);
  }

  if (dial > 0) {
    zoom(pixels.data(), dial);
  }

  // Double the height of the character.
  if ((mat_ & 0x80) != 0) {
    zoom(pixels.data(), (y & 0x01) != 0 ? 0x0c : 0x03);
  }

  draw_char_40(pixels.data(), static_cast<std::uint16_t>(x + 1), static_cast<std::uint16_t>(y + 1));
}

void Ef9345::quadrichrome40(std::uint8_t c, std::uint8_t b, std::uint8_t a, std::uint16_t x, std::uint16_t y) {
  // C0-6 = character code, B1 = low resolution, B2 = subset index, B3-5 = set number, A0-6 = 4-colour palette.
  if (variant_ == Variant::Ts9347) {
    // No quadrichrome support in the TS9347.
    return;
  }

  // Quadrichrome does not support double size.
  last_dial_[x] = 0;

  std::array<std::uint8_t, 8> colour_table{};
  for (std::uint8_t i = 0; i < 8; ++i) {
    colour_table[i] = 7;
  }
  std::uint8_t n = 0;
  for (std::uint8_t i = 0; i < 8; ++i) {
    if (((a >> i) & 1) != 0) {
      colour_table[n++] = i;
    }
  }

  const bool low_resolution = ((b >> 1) & 1) != 0;
  const std::uint8_t ram_block = bitswap3(b, 5, 3, 4);  // B5 B3 B4
  const std::uint8_t ram_x = c & 0x03;
  const std::uint8_t ram_y = (c >> 2) & 0x1f;
  std::uint16_t ram_index = static_cast<std::uint16_t>(0x0800 * ram_block + 0x40 * ram_y + ram_x);
  if (low_resolution) {
    ram_index = static_cast<std::uint16_t>(ram_index + 5 * (b & 0x04));
  }

  std::array<std::uint8_t, 80> pixels{};
  std::uint8_t j = 0;
  for (std::uint8_t i = 0; i < 10; ++i) {
    const std::uint8_t ch =
        read_char(0x0c, static_cast<std::uint16_t>(ram_index + 4 * (i >> (low_resolution ? 1 : 0))));
    pixels[j] = colour_table[(ch & 0x03) >> 0];
    pixels[j + 1] = pixels[j];
    j += 2;
    pixels[j] = colour_table[(ch & 0x0c) >> 2];
    pixels[j + 1] = pixels[j];
    j += 2;
    pixels[j] = colour_table[(ch & 0x30) >> 4];
    pixels[j + 1] = pixels[j];
    j += 2;
    pixels[j] = colour_table[(ch & 0xc0) >> 6];
    pixels[j + 1] = pixels[j];
    j += 2;
  }

  draw_char_40(pixels.data(), static_cast<std::uint16_t>(x + 1), static_cast<std::uint16_t>(y + 1));
}

void Ef9345::bichrome80(std::uint8_t c, std::uint8_t a, std::uint16_t x, std::uint16_t y, bool cursor) {
  std::array<std::uint8_t, 60> pixels{};
  bool insert;
  if (variant_ == Variant::Ef9345) {
    insert = ((dor_ >> (((a & 1) != 0) ? 7 : 3)) & 1) != 0;
  } else {
    // The TS9347 takes the insert bit directly from A0.
    insert = (a & 1) != 0;
  }
  std::uint8_t foreground = static_cast<std::uint8_t>((dor_ >> (((a & 1) != 0) ? 4 : 0)) & 7);
  std::uint8_t background = static_cast<std::uint8_t>(mat_ & 7);

  if (variant_ == Variant::Ts9347 || (c & 0x80) == 0) {
    // Alphanumeric G0 set (and G11 right after it on the TS9347).
    const std::uint8_t index = (c & 0x80) != 0 ? 3 : 0;
    const bool underline = (a & 0x02) != 0;
    const bool flash = (a & 0x04) != 0;
    const bool negative = (a & 0x08) != 0;

    const Colours colours = make_colours(background, foreground, insert, flash, false, negative, cursor);
    background = colours.background;
    foreground = colours.foreground;
    const bool underline_now = underline != colours.underline;

    const std::uint16_t d =
        static_cast<std::uint16_t>(((c >> 2) & 0x1f) * 0x40 + (c & 0x03));  // character position
    std::uint16_t j = 0;
    for (std::uint16_t i = 0; i < 10; ++i) {
      const std::uint8_t ch = read_char(index, static_cast<std::uint16_t>(d + 4 * i));
      for (std::uint8_t bit = 0; bit < 6; ++bit) {
        pixels[j++] = ((ch >> bit) & 1) != 0 ? foreground : background;
      }
    }
    if (underline_now) {
      std::fill_n(&pixels[54], 6, foreground);
    }
  } else {
    // Dedicated mosaic set (EF9345 only): A1-3 and C0-6 are ten blocks of 6 pixels.
    const Colours colours = make_colours(background, foreground, insert, false, false, false, cursor);
    const std::uint8_t ink = colours.foreground;
    const std::uint8_t paper = colours.background;
    pixels[0] = ((c >> 0) & 1) != 0 ? ink : paper;
    pixels[3] = ((c >> 1) & 1) != 0 ? ink : paper;
    pixels[12] = ((c >> 2) & 1) != 0 ? ink : paper;
    pixels[15] = ((c >> 3) & 1) != 0 ? ink : paper;
    pixels[24] = ((c >> 4) & 1) != 0 ? ink : paper;
    pixels[27] = ((c >> 5) & 1) != 0 ? ink : paper;
    pixels[36] = ((c >> 6) & 1) != 0 ? ink : paper;
    pixels[39] = ((a >> 1) & 1) != 0 ? ink : paper;
    pixels[48] = ((a >> 2) & 1) != 0 ? ink : paper;
    pixels[51] = ((a >> 3) & 1) != 0 ? ink : paper;
    for (std::uint16_t i = 0; i < 60; i += 12) {
      pixels[i + 6] = pixels[i];
      pixels[i + 9] = pixels[i + 3];
    }
    for (std::uint16_t i = 0; i < 60; i += 3) {
      pixels[i + 2] = pixels[i];
      pixels[i + 1] = pixels[i];
    }
    if (colours.underline) {
      std::fill_n(&pixels[54], 6, foreground);
    }
  }

  draw_char_80(pixels.data(), static_cast<std::uint16_t>(x + 1), static_cast<std::uint16_t>(y + 1));
}

void Ef9345::make_char_16x40(std::uint16_t x, std::uint16_t y) {
  const std::uint16_t iblock =
      ((mat_ & 0x80) != 0 && y > 1) ? index_block(x, static_cast<std::uint16_t>(y / 2)) : index_block(x, y);
  const std::uint8_t a = video_ram_[(block_ + iblock) & (video_ram_.size() - 1)];
  const std::uint8_t b = video_ram_[(block_ + iblock + 0x0800) & (video_ram_.size() - 1)];

  const std::uint8_t dial = get_dial(static_cast<std::uint8_t>(x), ((a & 0x80) != 0) ? 0 : bitswap2(a, 4, 5));

  // Type and address of the character.
  std::uint8_t type = static_cast<std::uint8_t>(((b & 0x80) >> 4) | ((a & 0x80) >> 6));
  std::uint16_t address = static_cast<std::uint16_t>(((b >> 2) & 0x1f) * 0x40 + (b & 0x03));

  // Reset the attribute latches at the start of a line.
  if (x == 0) {
    latch_m_ = latch_i_ = latch_u_ = latch_c0_ = 0;
  }

  // Delimiter.
  if ((b & 0xe0) == 0x80) {
    type = 0;
    address = static_cast<std::uint16_t>(((127 >> 2) * 0x40) + (127 & 0x03));  // character 127 (negative space)
    latch_m_ = static_cast<std::uint8_t>(b & 1);
    latch_i_ = static_cast<std::uint8_t>((b & 2) >> 1);
    latch_u_ = static_cast<std::uint8_t>((b & 4) >> 2);
  }

  if ((a & 0x80) != 0) {
    latch_c0_ = static_cast<std::uint8_t>((a & 0x70) >> 4);
  }

  const std::uint8_t background = latch_c0_;
  const std::uint8_t foreground = static_cast<std::uint8_t>(a & 0x07);
  const bool insert = latch_i_ != 0;
  const bool flash = ((a >> 3) & 1) != 0;
  const bool conceal = latch_m_ != 0;
  const bool negative = ((a & 0x80) != 0) ? false : (((a >> 6) & 1) != 0);
  const bool underline = latch_u_ != 0;

  bichrome40(type, address, dial, iblock, x, y, background, foreground, insert, flash, conceal, negative, underline);
}

void Ef9345::make_char_24x40(std::uint16_t x, std::uint16_t y) {
  const std::uint16_t iblock =
      ((mat_ & 0x80) != 0 && y > 1) ? index_block(x, static_cast<std::uint16_t>(y / 2)) : index_block(x, y);
  const std::uint8_t c = video_ram_[(block_ + iblock) & (video_ram_.size() - 1)];
  const std::uint8_t b = video_ram_[(block_ + iblock + 0x0800) & (video_ram_.size() - 1)];
  const std::uint8_t a = video_ram_[(block_ + iblock + 0x1000) & (video_ram_.size() - 1)];

  if ((b & 0xc0) == 0xc0) {
    quadrichrome40(c, b, a, x, y);
    return;
  }

  const std::uint8_t dial = get_dial(static_cast<std::uint8_t>(x), bitswap2(b, 1, 3));

  // Type and address of the character.
  const std::uint16_t address = static_cast<std::uint16_t>(((c >> 2) & 0x1f) * 0x40 + (c & 0x03));
  std::uint8_t type = static_cast<std::uint8_t>((b & 0xf0) >> 4);
  if (variant_ == Variant::Ts9347 && (type & 0x8) == 0) {
    type &= 0x3;  // drop the i2 bit, which is not part of the type
  }

  const std::uint8_t background = static_cast<std::uint8_t>(a & 0x07);
  const std::uint8_t foreground = static_cast<std::uint8_t>((a >> 4) & 0x07);
  const bool insert = (b & 1) != 0;
  const bool flash = ((a >> 3) & 1) != 0;
  const bool conceal = ((b >> 2) & 1) != 0;
  const bool negative = ((a >> 7) & 1) != 0;
  const bool underline = ((((type & 0x6) == 0) || ((type & 0xc) == 0x4)) ? ((b >> 4) & 1) : 0) != 0;

  bichrome40(type, address, dial, iblock, x, y, background, foreground, insert, flash, conceal, negative, underline);
}

void Ef9345::make_char_12x80(std::uint16_t x, std::uint16_t y) {
  const std::uint16_t iblock = index_block(x, y);
  const bool cursor_odd = ((registers_[7] >> 7) & 1) != 0;

  std::uint8_t i = static_cast<std::uint8_t>(registers_[6] & 0x1f);
  if (i < 8) {
    i &= 1;
  }
  const bool cursor = iblock == static_cast<std::uint16_t>(0x40 * i + (registers_[7] & 0x3f));

  const std::uint16_t attr = (block_ + iblock + 0x1000) & (video_ram_.size() - 1);
  bichrome80(video_ram_[(block_ + iblock) & (video_ram_.size() - 1)],
             static_cast<std::uint8_t>((video_ram_[attr] >> 4) & 0x0f), static_cast<std::uint16_t>(2 * x), y,
             cursor && !cursor_odd);
  bichrome80(video_ram_[(block_ + iblock + 0x0800) & (video_ram_.size() - 1)],
             static_cast<std::uint8_t>(video_ram_[attr] & 0x0f), static_cast<std::uint16_t>(2 * x + 1), y,
             cursor && cursor_odd);
}

void Ef9345::draw_border(std::uint16_t line) {
  if (char_mode_ == CharMode::Mode12x80 || char_mode_ == CharMode::Mode8x80) {
    for (int i = 0; i < 82; ++i) {
      draw_char_80(border_.data(), static_cast<std::uint16_t>(i), line);
    }
  } else {
    for (int i = 0; i < 42; ++i) {
      draw_char_40(border_.data(), static_cast<std::uint16_t>(i), line);
    }
  }
}

void Ef9345::make_char(std::uint16_t x, std::uint16_t y) {
  switch (char_mode_) {
  case CharMode::Mode24x40:
    make_char_24x40(x, y);
    break;
  case CharMode::ModeVar40:
  case CharMode::Mode8x80:
    // The variable-code 40-column and long-code 80-column modes are not emulated (MAME logs them too).
    break;
  case CharMode::Mode12x80:
    make_char_12x80(x, y);
    break;
  case CharMode::Mode16x40:
    make_char_16x40(x, y);
    break;
  }
}

void Ef9345::execute(std::uint8_t command) {
  state_ = 0;
  if ((registers_[5] & 0x3f) == 39) {
    state_ |= kStatusLineX;  // S4 (LXa) set
  }
  if ((registers_[7] & 0x3f) == 39) {
    state_ |= kStatusLineY;  // S5 (LXm) set
  }

  std::uint16_t address = index_ram(7);
  switch (command) {
  case 0x00:  // KRF: R1, R2, R3 -> RAM
  case 0x01:  // KRF: R1, R2, R3 -> RAM + increment
    set_busy(now_cache_, 4000);
    video_ram_[address] = registers_[1];
    video_ram_[(address + 0x0800) & (video_ram_.size() - 1)] = registers_[2];
    video_ram_[(address + 0x1000) & (video_ram_.size() - 1)] = registers_[3];
    if ((command & 1) != 0) {
      inc_x(7);
    }
    break;
  case 0x02:  // KRG: R1, R2 -> RAM
  case 0x03:  // KRG: R1, R2 -> RAM + increment
    set_busy(now_cache_, 5500);
    video_ram_[address] = registers_[1];
    video_ram_[(address + 0x0800) & (video_ram_.size() - 1)] = registers_[2];
    if ((command & 1) != 0) {
      inc_x(7);
    }
    break;
  case 0x05:  // CLF: clear page, 24-bit characters
  case 0x07:  // CLG: clear page, 16-bit characters
    set_busy(now_cache_, -1);
    for (int i = 0; i < 32 * 40; ++i) {
      address = index_ram(7);
      video_ram_[address] = registers_[1];
      video_ram_[(address + 0x0800) & (video_ram_.size() - 1)] = registers_[2];
      if (command == 0x05) {
        video_ram_[(address + 0x1000) & (video_ram_.size() - 1)] = registers_[3];
      }
      inc_x(7);
      if ((registers_[7] & 0x3f) == 0) {
        inc_y(6);
      }
    }
    break;
  case 0x08:  // KRF: RAM -> R1, R2, R3
  case 0x09:  // KRF: RAM -> R1, R2, R3 + increment
    set_busy(now_cache_, 7500);
    registers_[1] = video_ram_[address];
    registers_[2] = video_ram_[(address + 0x0800) & (video_ram_.size() - 1)];
    registers_[3] = video_ram_[(address + 0x1000) & (video_ram_.size() - 1)];
    if ((command & 1) != 0) {
      inc_x(7);
    }
    break;
  case 0x0a:  // KRG: RAM -> R1, R2
  case 0x0b:  // KRG: RAM -> R1, R2 + increment
    set_busy(now_cache_, 7500);
    registers_[1] = video_ram_[address];
    registers_[2] = video_ram_[(address + 0x0800) & (video_ram_.size() - 1)];
    if ((command & 1) != 0) {
      inc_x(7);
    }
    break;
  case 0x30:  // OCT: R1 -> RAM, main pointer
  case 0x31:  // OCT: R1 -> RAM, main pointer + increment
    set_busy(now_cache_, 4000);
    video_ram_[index_ram(7)] = registers_[1];
    if ((command & 1) != 0) {
      inc_x(7);
      if ((registers_[7] & 0x3f) == 0) {
        inc_y(6);
      }
    }
    break;
  case 0x34:  // OCT: R1 -> RAM, auxiliary pointer
  case 0x35:  // OCT: R1 -> RAM, auxiliary pointer + increment
    set_busy(now_cache_, 4000);
    video_ram_[index_ram(5)] = registers_[1];
    if ((command & 1) != 0) {
      inc_x(5);
    }
    break;
  case 0x38:  // OCT: RAM -> R1, main pointer
  case 0x39:  // OCT: RAM -> R1, main pointer + increment
    set_busy(now_cache_, 4500);
    registers_[1] = video_ram_[index_ram(7)];
    if ((command & 1) != 0) {
      inc_x(7);
      if ((registers_[7] & 0x3f) == 0) {
        inc_y(6);
      }
    }
    break;
  case 0x3c:  // OCT: RAM -> R1, auxiliary pointer
  case 0x3d:  // OCT: RAM -> R1, auxiliary pointer + increment
    set_busy(now_cache_, 4500);
    registers_[1] = video_ram_[index_ram(5)];
    if ((command & 1) != 0) {
      inc_x(5);
    }
    break;
  case 0x50:  // KRL: write one of 80 characters, 12 bits
  case 0x51:  // KRL: the same, plus increment
    set_busy(now_cache_, 12500);
    video_ram_[address] = registers_[1];
    switch ((address / 0x0800) & 1) {
    case 0: {
      const std::uint8_t old = video_ram_[(address + 0x1000) & (video_ram_.size() - 1)];
      video_ram_[(address + 0x1000) & (video_ram_.size() - 1)] =
          static_cast<std::uint8_t>((old & 0x0f) | (registers_[3] & 0xf0));
      break;
    }
    case 1: {
      const std::uint8_t old = video_ram_[(address + 0x0800) & (video_ram_.size() - 1)];
      video_ram_[(address + 0x0800) & (video_ram_.size() - 1)] =
          static_cast<std::uint8_t>((old & 0xf0) | (registers_[3] & 0x0f));
      break;
    }
    default:
      break;
    }
    if ((command & 1) != 0) {
      if ((registers_[7] & 0x80) == 0) {
        registers_[7] |= 0x80;
        return;
      }
      registers_[7] &= static_cast<std::uint8_t>(~0x80);
      inc_x(7);
    }
    break;
  case 0x58:  // KRL: read one of 80 characters, 12 bits
  case 0x59:  // KRL: the same, plus increment
    set_busy(now_cache_, 11500);
    registers_[1] = video_ram_[address];
    switch ((address / 0x0800) & 1) {
    case 0:
      registers_[3] = video_ram_[(address + 0x1000) & (video_ram_.size() - 1)];
      break;
    case 1:
      registers_[3] = video_ram_[(address + 0x0800) & (video_ram_.size() - 1)];
      break;
    default:
      break;
    }
    if ((command & 1) != 0) {
      if ((registers_[7] & 0x80) == 0) {
        registers_[7] |= 0x80;
        break;
      }
      // MAME has &= 0x80 here (which clears the x coordinate); the bit KRL toggles is bit 7 only.
      registers_[7] &= static_cast<std::uint8_t>(~0x80);
      inc_x(7);
    }
    break;
  case 0x80:  // IND: R1 -> ROM (impossible)
    break;
  case 0x81:  // IND: R1 -> TGS
  case 0x82:  // IND: R1 -> MAT
  case 0x83:  // IND: R1 -> PAT
  case 0x84:  // IND: R1 -> DOR
  case 0x87:  // IND: R1 -> ROR
    set_busy(now_cache_, 2000);
    switch (command & 7) {
    case 1:
      tgs_ = registers_[1];
      break;
    case 2:
      mat_ = registers_[1];
      break;
    case 3:
      pat_ = registers_[1];
      break;
    case 4:
      dor_ = registers_[1];
      break;
    case 7:
      ror_ = registers_[1];
      break;
    default:
      break;
    }
    set_video_mode();
    state_ &= 0x8f;  // reset S4 (LXa), S5 (LXm), S6 (Al)
    break;
  case 0x88:  // IND: ROM -> R1
  case 0x89:  // IND: TGS -> R1
  case 0x8a:  // IND: MAT -> R1
  case 0x8b:  // IND: PAT -> R1
  case 0x8c:  // IND: DOR -> R1
  case 0x8f:  // IND: ROR -> R1
    set_busy(now_cache_, 3500);
    switch (command & 7) {
    case 0: {
      std::uint8_t type = static_cast<std::uint8_t>(((registers_[6] & 0x20) >> 3) | ((registers_[7] & 0x40) >> 5) |
                                                    ((registers_[7] & 0x80) >> 7));
      if (variant_ == Variant::Ts9347) {
        type &= 0x3;  // 4-7 are aliases of 0-3 on the TS9347
      }
      const std::uint16_t addr =
          static_cast<std::uint16_t>(((registers_[6] & 0x1f) << 6) | (registers_[7] & 0x3f));
      registers_[1] = read_char(type, addr);  // read a slice from the ROM
      break;
    }
    case 1:
      registers_[1] = tgs_;
      break;
    case 2:
      registers_[1] = mat_;
      break;
    case 3:
      registers_[1] = pat_;
      break;
    case 4:
      registers_[1] = dor_;
      break;
    case 7:
      registers_[1] = ror_;
      break;
    default:
      break;
    }
    state_ &= 0x8f;  // reset S4 (LXa), S5 (LXm), S6 (Al)
    break;
  case 0x90:  // NOP
  case 0x91:  // NOP
  case 0x95:  // VRM: vertical sync mask reset
  case 0x99:  // VSM: vertical sync mask set
    set_busy(now_cache_, 1000);
    break;
  case 0xb0:  // INY: increment Y
    set_busy(now_cache_, 2000);
    inc_y(6);
    state_ &= 0x8f;
    break;
  case 0xd5:  // MVB: move buffer, MP -> AP, stop
  case 0xd6:  // MVB: move buffer, MP -> AP, no stop
  case 0xd9:  // MVB: move buffer, AP -> MP, stop
  case 0xda:  // MVB: move buffer, AP -> MP, no stop
  case 0xe5:  // MVD: move double buffer, stop
  case 0xe6:  // MVD: move double buffer, no stop
  case 0xe9:  // MVD: move double buffer, stop
  case 0xea:  // MVD: move double buffer, no stop
  case 0xf5:  // MVT: move triple buffer, stop
  case 0xf6:  // MVT: move triple buffer, no stop
  case 0xf9:  // MVT: move triple buffer, stop
  case 0xfa:  // MVT: move triple buffer, no stop
  {
    const std::uint8_t planes = static_cast<std::uint8_t>((command >> 4) - 0x0c);
    const int source_reg = ((command & 0x04) != 0) ? 7 : 5;
    const int dest_reg = ((command & 0x04) != 0) ? 5 : 7;
    int busy = 2000;

    for (int i = 0; i < 32 * 40; ++i) {
      const std::uint16_t source = index_ram(source_reg);
      const std::uint16_t dest = index_ram(dest_reg);
      video_ram_[dest] = video_ram_[source];
      if (planes > 1) {
        video_ram_[(dest + 0x0800) & (video_ram_.size() - 1)] =
            video_ram_[(source + 0x0800) & (video_ram_.size() - 1)];
      }
      if (planes > 2) {
        video_ram_[(dest + 0x1000) & (video_ram_.size() - 1)] =
            video_ram_[(source + 0x1000) & (video_ram_.size() - 1)];
      }

      inc_x(source_reg);
      inc_x(dest_reg);
      if ((registers_[5] & 0x3f) == 0 && (command & 1) != 0) {
        break;
      }

      if ((registers_[7] & 0x3f) == 0) {
        if ((command & 1) != 0) {
          break;
        }
        inc_y(6);
      }

      busy += 4000 * planes;
    }
    state_ &= 0x8f;
    set_busy(now_cache_, busy);
    break;
  }
  case 0x40:  // KRC: R1 -> RAM (not emulated in MAME)
  case 0x41:  // KRC: R1 -> RAM + increment (not emulated in MAME)
  case 0x48:  // KRC: 80 characters, 8 bits (not emulated in MAME)
  case 0x49:  // KRC: 80 characters, 8 bits (not emulated in MAME)
  default:
    break;
  }
}

void Ef9345::inc_x(int r) {
  std::uint8_t i = static_cast<std::uint8_t>((registers_[r] & 0x3f) + 1);
  if (i > 39) {
    i = static_cast<std::uint8_t>(i - 40);
    state_ |= 0x40;
  }
  registers_[r] = static_cast<std::uint8_t>((registers_[r] & 0xc0) | i);
}

void Ef9345::inc_y(int r) {
  std::uint8_t i = static_cast<std::uint8_t>((registers_[r] & 0x1f) + 1);
  if (i > 31) {
    i = static_cast<std::uint8_t>(i - 24);
  }
  registers_[r] = static_cast<std::uint8_t>((registers_[r] & 0xe0) | i);
}

std::uint16_t Ef9345::index_ram(int r) const {
  const std::uint8_t x = registers_[r];
  std::uint8_t y = registers_[r - 1];
  if (y < 8) {
    y &= 1;
  }
  return static_cast<std::uint16_t>((x & 0x3f) | ((x & 0x40) << 6) | ((x & 0x80) << 4) | ((y & 0x1f) << 6) |
                                    ((y & 0x20) << 8));
}

void Ef9345::update_scanline(int scanline, std::int64_t now) {
  sync_timers(now);
  if (scanline == 250) {
    // Past the end of the screen: clear the VSYNC flag.
    state_ &= static_cast<std::uint8_t>(~kStatusVSync);
  }

  // Interrupting a running command delays its completion.
  if (busy_ && !busy_forever_) {
    busy_until_ += ticks_of_ns(kScanlineDelayNs);
  }

  // The margin at the left and right sides of the row we are about to update; the row is
  // (scanline / 10) + 1, as MAME draws it.
  const auto row = static_cast<std::uint16_t>(scanline / 10 + 1);
  if (char_mode_ == CharMode::Mode12x80 || char_mode_ == CharMode::Mode8x80) {
    draw_char_80(border_.data(), 0, row);
    draw_char_80(border_.data(), 81, row);
  } else {
    draw_char_40(border_.data(), 0, row);
    draw_char_40(border_.data(), 41, row);
  }

  if (scanline == 0) {
    state_ |= kStatusVSync;

    // A blank row as the top margin, then the first row of text.
    draw_border(0);
    if ((pat_ & kPatTopBulk) != 0) {
      for (std::uint16_t i = 0; i < 40; ++i) {
        make_char(i, 0);
      }
    } else {
      for (std::uint16_t i = 0; i < 42; ++i) {
        draw_char_40(border_.data(), i, 1);
      }
    }
  } else if (scanline < 120) {
    if ((pat_ & kPatBottomBulk) != 0) {
      for (std::uint16_t i = 0; i < 40; ++i) {
        make_char(i, static_cast<std::uint16_t>(scanline / 10));
      }
    } else {
      draw_border(static_cast<std::uint16_t>(scanline / 10));
    }
  } else if (scanline < 250) {
    if (variant_ == Variant::Ts9347) {
      for (std::uint16_t i = 0; i < 40; ++i) {
        make_char(i, static_cast<std::uint16_t>(scanline / 10));
      }
    } else {
      if ((pat_ & kPatLowerBulk) != 0) {  // lower bulk enable
        for (std::uint16_t i = 0; i < 40; ++i) {
          make_char(i, static_cast<std::uint16_t>(scanline / 10));
        }
      } else {
        draw_border(static_cast<std::uint16_t>(scanline / 10));
      }

      // After the last row of text, an extra blank row as the bottom margin.
      if (scanline == 240) {
        draw_border(26);
      }
    }
  }
}

std::uint8_t Ef9345::read(int offset, std::int64_t now) {
  sync_timers(now);
  if ((offset & 7) != 0) {
    return registers_[offset & 7];
  }
  const std::uint8_t result = static_cast<std::uint8_t>(busy_ ? (state_ | kStatusBusy) : (state_ & 0x7f));
  state_ = result;
  return result;
}

void Ef9345::write(int offset, std::uint8_t data, std::int64_t now) {
  sync_timers(now);
  registers_[offset & 7] = data;
  if ((offset & 8) != 0) {
    execute(registers_[0]);
  }
}

void Ef9345::sync_state(emu::StateArchive& ar) {
  ar.section("ef9345", 1, [&] {
    ar.sync_array("palette", std::span(palette_));
    ar.sync("screen_width", screen_width_);
    ar.sync("char_mode", char_mode_);
    ar.sync_array("registers", std::span(registers_));
    ar.sync("state", state_);
    ar.sync("tgs", tgs_);
    ar.sync("mat", mat_);
    ar.sync("pat", pat_);
    ar.sync("dor", dor_);
    ar.sync("ror", ror_);
    ar.sync_array("border", std::span(border_));
    ar.sync("block", block_);
    ar.sync_array("ram_base", std::span(ram_base_));
    ar.sync("blink_phase", blink_phase_);
    ar.sync("blink_next", blink_next_);
    ar.sync("busy_until", busy_until_);
    ar.sync("busy", busy_);
    ar.sync("busy_forever", busy_forever_);
    ar.sync_array("last_dial", std::span(last_dial_));
    ar.sync("latch_c0", latch_c0_);
    ar.sync("latch_m", latch_m_);
    ar.sync("latch_i", latch_i_);
    ar.sync("latch_u", latch_u_);
    ar.sync_vector("video_ram", video_ram_);
    ar.sync_vector("screen", screen_);
  });
}

} // namespace vitrine::devices
