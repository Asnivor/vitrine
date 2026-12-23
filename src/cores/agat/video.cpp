// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The modes are the technical description's (agatcomp.ru, "Техническое описание", section 4.3) and MAME's agat7.cpp and
// agat9.cpp (BSD-3-Clause, Sergey Svishchev); where a line's cells begin is from the Agat-9's own timing PROM, D61.

#include "cores/agat/video.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::agat {
namespace {

constexpr int kCentre = 296; // the middle of every mode's picture, in the visible width
constexpr int kGraphicsWidth = 512;
constexpr int kAppleWidth = 560;
constexpr int kAppleTop = 32;
constexpr int kAppleLines = 192;
constexpr int kAppleMixedLines = 160;
constexpr std::size_t kAppleColumns = 40;

constexpr std::uint8_t kWhite = 7;
constexpr std::uint8_t kTwice = 0x80; // twice the characters or dots a line

// Bits 0 to 2 are red, green and blue; bit 3 halves the light.
constexpr std::array<std::uint32_t, 16> make_colours() {
  std::array<std::uint32_t, 16> colours{};
  for (std::uint32_t index = 0; index < colours.size(); ++index) {
    const std::uint32_t light = (index & 8) != 0 ? 0x7F : 0xFF;
    const std::uint32_t red = (index & 1) != 0 ? light : 0;
    const std::uint32_t green = (index & 2) != 0 ? light : 0;
    const std::uint32_t blue = (index & 4) != 0 ? light : 0;
    colours[index] = 0xFF000000u | (red << 16) | (green << 8) | blue;
  }
  return colours;
}
constexpr std::array<std::uint32_t, 16> kColours = make_colours();

// The Agat-9's four palettes. The Agat-7 has the first of each.
constexpr std::array<std::uint8_t, 4> kTextGround = {0, 4, 0, 5};
constexpr std::array<std::array<std::uint8_t, 2>, 4> kTwoColours = {{{0, 7}, {7, 0}, {0, 2}, {2, 0}}};
constexpr std::array<std::array<std::uint8_t, 4>, 4> kFourColours = {
    {{0, 1, 2, 4}, {7, 1, 2, 4}, {0, 0, 2, 4}, {0, 1, 0, 4}}};

// The Apple's lines are not in order: eight of a character are 1K apart, and three characters share each 128 bytes.
constexpr std::size_t apple_row(std::size_t character_row) {
  return ((character_row & 7) << 7) + (character_row >> 3) * kAppleColumns;
}

} // namespace

Video::Video(Kind kind, std::span<const std::uint8_t> ram, std::span<const std::uint8_t> font)
    : kind_(kind), ram_(ram), font_(font),
      pixels_(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(kHeight), kColours[0]) {}

void Video::power_on() {
  mode_ = 0;
  palette_ = 0;
  apple_ = false;
  apple_graphics_ = false;
  apple_mixed_ = false;
  apple_second_page_ = false;
}

void Video::choose(std::uint8_t mode) {
  mode_ = mode;
  apple_ = false;
}

void Video::choose_apple(int port) {
  constexpr int kPalettePorts = 8;
  const bool on = (port & 1) != 0;
  if (port >= kPalettePorts) {
    const int bit = (port >> 1) & 1;
    if (port < kPalettePorts + 4) {
      palette_ = static_cast<std::uint8_t>((palette_ & ~(1 << bit)) | (on ? 1 << bit : 0));
    }
    return;
  }
  apple_ = true;
  switch (port >> 1) {
  case 0:
    apple_graphics_ = !on;
    break;
  case 1:
    apple_mixed_ = on;
    break;
  case 2:
    apple_second_page_ = on;
    break;
  default: // the coarse graphics are left out of the Agat
    break;
  }
}

void Video::end_frame() {
  draw_until(kPictureLines, 0);
  ++frames_;
}

void Video::draw_until(int line, int dot) {
  while (next_line_ < std::min(line, kPictureLines)) {
    draw_line(next_line_, next_dot_, kWidth);
    ++next_line_;
    next_dot_ = 0;
  }
  const int end = std::clamp(dot - kFirstDot, 0, kWidth);
  if (next_line_ == line && line < kPictureLines && end > next_dot_) {
    draw_line(line, next_dot_, end);
    next_dot_ = end;
  }
}

void Video::draw_line(int line, int first, int last) {
  dots_.fill(0);
  if (apple_) {
    draw_apple(line);
  } else {
    draw_agat(line);
  }
  std::uint32_t* out = pixels_.data() + static_cast<std::ptrdiff_t>(line + kTopBorder) * kWidth;
  for (int dot = first; dot < last; ++dot) {
    out[dot] = kColours[dots_[static_cast<std::size_t>(dot)]];
  }
}

void Video::put(int& at, int dots, std::uint8_t colour) {
  std::fill_n(dots_.begin() + at, dots, colour);
  at += dots;
}

void Video::draw_agat(int line) {
  switch (mode_ & 3) {
  case 0:
    if (kind_ == Kind::Agat9) {
      draw_four_colours(line);
    } else {
      draw_sixteen_colours(line);
    }
    break;
  case 1:
    draw_sixteen_colours(line);
    break;
  case 2:
    draw_text(line);
    break;
  default:
    draw_two_colours(line);
    break;
  }
}

void Video::draw_text(int line) {
  constexpr std::size_t kRowBytes = 64; // a character and its attribute, or two characters
  constexpr std::uint8_t kColourBits = 0x07;
  constexpr std::uint8_t kFlash = 0x08;
  constexpr std::uint8_t kDim = 0x10;
  constexpr std::uint8_t kNormal = 0x20;
  constexpr int kFlashFrames = 8;
  const bool narrow = (mode_ & kTwice) != 0;
  const std::size_t page = static_cast<std::size_t>((mode_ & ~kTwice) - 2) << 9;
  const std::size_t row = page + static_cast<std::size_t>(line / 8) * kRowBytes;
  const std::size_t glyph_line = static_cast<std::size_t>(line % 8);
  const int width = glyph_width();
  const bool flashed = (frames_ / kFlashFrames) % 2 != 0;
  const auto& two = kTwoColours[palette_];
  const bool inverse_page = (page & 0x800) == 0;
  int at = kCentre - 32 * width;
  for (std::size_t column = 0; column < kRowBytes; column += narrow ? 1 : 2) {
    std::uint8_t ink = two[inverse_page ? 0 : 1];
    std::uint8_t ground = two[inverse_page ? 1 : 0];
    if (!narrow) {
      const std::uint8_t attribute = byte(row + column + 1);
      ink = static_cast<std::uint8_t>((attribute & kColourBits) | ((attribute & kDim) != 0 ? 8 : 0));
      ground = kTextGround[palette_];
      const bool flashing = (attribute & (kFlash | kNormal)) == kFlash;
      if ((attribute & kNormal) == 0 && !(flashing && flashed)) {
        std::swap(ink, ground);
      }
    }
    const std::uint8_t glyph = font_[byte(row + column) * std::size_t{8} + glyph_line];
    for (int bit = width - 1; bit >= 0; --bit) {
      put(at, narrow ? 1 : 2, ((glyph >> bit) & 1) != 0 ? ink : ground);
    }
  }
}

void Video::draw_two_colours(int line) {
  const auto& two = kTwoColours[palette_];
  const bool fine = (mode_ & kTwice) != 0 && kind_ == Kind::Agat9;
  const auto row = static_cast<std::size_t>(line);
  std::size_t from = 0;
  if (kind_ == Kind::Agat7) {
    from = (static_cast<std::size_t>(mode_ & 0x30) << 9) + row * 32;
  } else if (fine) {
    from = (static_cast<std::size_t>(mode_ & 0x60) << 9) + (static_cast<std::size_t>(mode_ & 8) << 13) + row / 2 * 64 +
           (row % 2) * 0x2000;
  } else {
    from = (static_cast<std::size_t>(mode_ & 0x70) << 9) + (static_cast<std::size_t>(mode_ & 8) << 13) + row * 32;
  }
  const std::size_t bytes = fine ? 64 : 32;
  int at = kCentre - kGraphicsWidth / 2;
  for (std::size_t column = 0; column < bytes; ++column) {
    const std::uint8_t dots = byte(from + column);
    for (int bit = 7; bit >= 0; --bit) {
      put(at, fine ? 1 : 2, two[static_cast<std::size_t>((dots >> bit) & 1)]);
    }
  }
}

void Video::draw_four_colours(int line) {
  const auto& four = kFourColours[palette_];
  const auto row = static_cast<std::size_t>(line);
  const std::size_t from = (static_cast<std::size_t>(mode_ & 0x60) << 9) + (static_cast<std::size_t>(mode_ & 8) << 13) +
                           row / 2 * 64 + (row % 2) * 0x2000;
  int at = kCentre - kGraphicsWidth / 2;
  for (std::size_t column = 0; column < 64; ++column) {
    const std::uint8_t dots = byte(from + column);
    for (int bit = 6; bit >= 0; bit -= 2) {
      put(at, 2, four[static_cast<std::size_t>((dots >> bit) & 3)]);
    }
  }
}

void Video::draw_sixteen_colours(int line) {
  const auto row = static_cast<std::size_t>(line);
  std::size_t from = 0;
  std::size_t bytes = 64;
  if (kind_ == Kind::Agat9) {
    from = (static_cast<std::size_t>(mode_ & 0x70) << 9) + (static_cast<std::size_t>(mode_ & 8) << 13) + row / 2 * 64;
  } else if ((mode_ & 3) == 1) {
    from = (static_cast<std::size_t>(mode_ & 0x30) << 9) + row / 2 * 64;
  } else {
    from = (static_cast<std::size_t>(mode_ & 0x3C) << 9) + row / 4 * 32;
    bytes = 32;
  }
  const int width = kGraphicsWidth / static_cast<int>(bytes) / 2;
  int at = kCentre - kGraphicsWidth / 2;
  for (std::size_t column = 0; column < bytes; ++column) {
    const std::uint8_t pair = byte(from + column);
    put(at, width, static_cast<std::uint8_t>(pair >> 4));
    put(at, width, static_cast<std::uint8_t>(pair & 0x0F));
  }
}

void Video::draw_apple(int line) {
  const int row = line - kAppleTop;
  if (row < 0 || row >= kAppleLines) {
    return;
  }
  if (apple_graphics_ && !(apple_mixed_ && row >= kAppleMixedLines)) {
    draw_apple_graphics(static_cast<std::size_t>(row));
  } else {
    draw_apple_text(line, static_cast<std::size_t>(row));
  }
}

void Video::draw_apple_text(int line, std::size_t row) {
  constexpr int kFlashFrames = 8;
  constexpr int kGlyphWidth = 7;
  const std::size_t from = (apple_second_page_ ? 0x800u : 0x400u) + apple_row(row / 8);
  const auto& two = kTwoColours[palette_];
  const bool flashed = (frames_ / kFlashFrames) % 2 != 0;
  int at = kCentre - kAppleWidth / 2;
  for (std::size_t column = 0; column < kAppleColumns; ++column) {
    std::size_t code = byte(from + column);
    const bool flashing = code >= 0x40 && code < 0x80;
    if (flashing) {
      code &= 0x3F;
    }
    std::uint8_t glyph = font_[code * 8 + static_cast<std::size_t>(line % 8)];
    if (flashing && flashed) {
      glyph = static_cast<std::uint8_t>(~glyph);
    }
    for (int bit = kGlyphWidth - 1; bit >= 0; --bit) {
      put(at, 2, two[static_cast<std::size_t>((glyph >> bit) & 1)]);
    }
  }
}

// Two dots side by side are white. One alone takes its colour from where it stands and its byte's top bit.
void Video::draw_apple_graphics(std::size_t row) {
  constexpr std::array<std::array<std::uint8_t, 2>, 2> kArtefacts = {{{5, 2}, {4, 1}}};
  constexpr std::size_t kByteDots = 7;
  constexpr std::size_t kDots = kAppleColumns * kByteDots;
  const std::size_t from = (apple_second_page_ ? 0x4000u : 0x2000u) + (row % 8) * 0x400 + apple_row(row / 8);
  const auto lit = [&](std::size_t dot) {
    return dot < kDots && ((byte(from + dot / kByteDots) >> (dot % kByteDots)) & 1) != 0;
  };
  int at = kCentre - kAppleWidth / 2;
  for (std::size_t dot = 0; dot < kDots; ++dot) {
    std::uint8_t colour = 0;
    if (lit(dot)) {
      const bool beside = lit(dot + 1) || (dot > 0 && lit(dot - 1));
      const std::size_t set = byte(from + dot / kByteDots) >> 7;
      colour = beside ? kWhite : kArtefacts[set][dot % 2];
    }
    put(at, 2, colour);
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("agat_video", 1, [&] {
    archive.sync("mode", mode_);
    archive.sync("palette", palette_);
    archive.sync("apple", apple_);
    archive.sync("apple_graphics", apple_graphics_);
    archive.sync("apple_mixed", apple_mixed_);
    archive.sync("apple_second_page", apple_second_page_);
    archive.sync("frames", frames_);
    palette_ &= 3;
  });
}

} // namespace vitrine::cores::agat
