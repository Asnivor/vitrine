// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From the Poly-1 Technical Manual (Polycorp), sections 2.7 to 2.10. The video port:
//
//   PA1, PA2  the colour added to graphics 1      PB0       teletext 2 on
//   PA3       teletext 1 on                       PB1       graphics 2 on
//   PA4       480 dots across, from both pages    PB2, PB3  the colour added to graphics 2
//   PA5       graphics 1 on                       PB4-PB6   the background: red, green, blue
//   PA6       mix the pages, not one over another

#include "cores/poly1/picture.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::cores::poly1 {
namespace {

constexpr int kPictureLines = 240;
constexpr int kGraphicsLines = 204;
constexpr int kTopBorder = (Picture::kVisibleLines - kPictureLines) / 2;
constexpr int kRowLines = 10;

constexpr std::uint8_t kTextOn = 0x08;
constexpr std::uint8_t kFine = 0x10;
constexpr std::uint8_t kGraphicsOn = 0x20;
constexpr std::uint8_t kMix = 0x40;
constexpr std::uint8_t kSecondTextOn = 0x01;
constexpr std::uint8_t kSecondGraphicsOn = 0x02;

constexpr std::array<std::uint8_t, 4> kDotColours = {4, 2, 1, 7};
constexpr std::array<std::uint8_t, 4> kAddedColours = {4, 2, 1, 0};

// The outputs give 0.7 V for a colour that is on and about 0.3 V for the background's.
constexpr std::uint32_t kFull = 0xFF;
constexpr std::uint32_t kDim = 0x6D;

constexpr std::uint32_t colour_of(int bits, std::uint32_t level) {
  std::uint32_t colour = 0xFF000000u;
  colour |= (bits & 1) != 0 ? level << 16 : 0;
  colour |= (bits & 2) != 0 ? level << 8 : 0;
  colour |= (bits & 4) != 0 ? level : 0;
  return colour;
}

// Six dots a byte, the top two bits giving their colour.
template <std::size_t Size>
void draw_graphics(std::span<const std::uint8_t> bytes, int added, int dot_width, int stride,
                   std::array<std::uint8_t, Size>& out, int start) {
  constexpr int kBits = 6;
  int at = start;
  for (const std::uint8_t byte : bytes) {
    const auto colour = static_cast<std::uint8_t>(kDotColours[byte >> kBits] | added);
    for (int dot = 0; dot < kBits; ++dot) {
      if (((byte << dot) & 0x20) != 0) {
        std::fill_n(out.begin() + at + static_cast<std::ptrdiff_t>(dot) * dot_width, dot_width, colour);
      }
    }
    at += stride;
  }
}

} // namespace

void Picture::start_field() {
  pixels_.fill(colour_of(0, 0));
  for (Text& text : text_) {
    text.chip.vsync();
    text.lower_half = false;
  }
}

void Picture::Text::draw(std::span<const std::uint8_t> page, int line, std::array<Colours, 2>& out) {
  constexpr std::uint8_t kDoubleHeight = 0x0D;
  constexpr std::uint8_t kInverse = 0x80;
  constexpr int kHalf = 6;
  const int row = line / kRowLines - (lower_half ? 1 : 0);
  const auto codes = page.subspan(static_cast<std::size_t>(row * kColumns), kColumns);
  for (std::size_t half = 0; half < out.size(); ++half) {
    chip.start_of_line();
    chip.byte(' ', true);
    chip.byte(' ', true);
    std::size_t at = 0;
    for (const std::uint8_t code : codes) {
      chip.byte(code & 0x7F, true);
      const int invert = (code & kInverse) != 0 ? 7 : 0;
      for (int part = 0; part < 2; ++part) {
        const devices::Saa5050::Dots dots = chip.emit(half != 0);
        for (int dot = 0; dot < kHalf; ++dot) {
          out[half][at++] = static_cast<std::uint8_t>((((dots.bits >> dot) & 1) != 0 ? dots.fg : dots.bg) ^ invert);
        }
      }
    }
  }
  chip.end_of_line();
  if (line % kRowLines == kRowLines - 1) {
    lower_half = !lower_half && std::ranges::any_of(codes, [](int code) { return (code & 0x7F) == kDoubleHeight; });
  }
}

void Picture::draw_line(int line, const Source& source) {
  constexpr std::size_t kPage = 0x400;
  constexpr int kLeft = (kWidth - kDots) / 2;
  constexpr int kByteDots = kDots / kColumns;
  line -= kTopBorder;
  if (line < 0 || line >= kPictureLines) {
    return;
  }
  // The chips run whether or not their page is shown.
  std::array<std::array<Colours, 2>, 2> text{};
  text_[0].draw(source.text.first(kPage), line, text[0]);
  text_[1].draw(source.text.subspan(kPage, kPage), line, text[1]);

  Colours graphics{};
  Colours second_graphics{};
  if (line < kGraphicsLines) {
    const auto start = static_cast<std::size_t>(line * kColumns);
    const auto bytes = source.graphics.subspan(start, kColumns);
    const auto second_bytes = source.second_graphics.subspan(start, kColumns);
    const int added = kAddedColours[(source.port_a >> 1) & 3];
    const int second_added = kAddedColours[(source.port_b >> 2) & 3];
    if ((source.port_a & kGraphicsOn) != 0 && (source.port_a & kFine) != 0) {
      draw_graphics(bytes, added, 1, kByteDots, graphics, 0);
      draw_graphics(second_bytes, added, 1, kByteDots, graphics, kByteDots / 2);
    } else if ((source.port_a & kGraphicsOn) != 0) {
      draw_graphics(bytes, added, 2, kByteDots, graphics, 0);
    }
    if ((source.port_b & kSecondGraphicsOn) != 0) {
      draw_graphics(second_bytes, second_added, 2, kByteDots, second_graphics, 0);
    }
  }

  const bool text_on = (source.port_a & kTextOn) != 0;
  const bool second_text_on = (source.port_b & kSecondTextOn) != 0;
  const bool mix = (source.port_a & kMix) != 0;
  const std::uint32_t background = colour_of(source.port_b >> 4, kDim);
  for (std::size_t half = 0; half < 2; ++half) {
    std::uint32_t* out = pixels_.data() +
                         static_cast<std::ptrdiff_t>((line + kTopBorder) * 2 + static_cast<int>(half)) * kWidth + kLeft;
    for (std::size_t dot = 0; dot < graphics.size(); ++dot) {
      const int second = second_text_on ? text[1][half][dot] : 0;
      int colour = text_on ? text[0][half][dot] : 0;
      if (colour == 0 && mix) {
        colour = graphics[dot] | second | second_graphics[dot];
      } else if (colour == 0) {
        colour = graphics[dot] != 0 ? graphics[dot] : (second != 0 ? second : second_graphics[dot]);
      }
      out[dot] = colour != 0 ? colour_of(colour, kFull) : background;
    }
  }
}

void Picture::sync_state(emu::StateArchive& archive) {
  archive.section("picture", 1, [&] {
    for (Text& text : text_) {
      text.chip.sync_state(archive);
      archive.sync("lower_half", text.lower_half);
    }
  });
}

} // namespace vitrine::cores::poly1
