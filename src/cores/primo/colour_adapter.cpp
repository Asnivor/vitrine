// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From the description of the colour Primo's adapter (primo.homeserver.hu) and its program. Where the palettes' times
// stand in the control row is as the C-64's own ROM writes them (&0576).

#include "cores/primo/colour_adapter.h"

namespace vitrine::cores::primo {
namespace {

constexpr int kPalettes = 3;
constexpr int kFirstColourRow = 1 + kPalettes;
constexpr int kForeground = 16; // a palette's second half
constexpr int kColourRowSpace = 252;

constexpr std::size_t kElementSize = 0;
constexpr std::size_t kPaletteList = 1;
constexpr std::uint8_t kListChanged = 0x80;
constexpr std::array<std::size_t, kPalettes + 1> kTimes = {0, 2, 4, 5};

struct Elements {
  int width;
  int height;
  int spare_rows; // between the palettes and the colours
  [[nodiscard]] int rows() const { return kColourRowSpace / (height + 1); }
  [[nodiscard]] int first_colour_row() const { return kFirstColourRow + spare_rows; }
  [[nodiscard]] int first_picture_row() const { return ColourAdapter::kRows - rows() * height; }
};

Elements elements_of(std::uint8_t control) {
  switch (control & 6) {
  case 2:
    return {6, 6, 0};
  case 6:
    return {6, 9, 2};
  default:
    return {4, 4, 2};
  }
}

// Three bits of red, three of green and two of blue, the highest first and each low when it shines.
std::uint32_t colour_of(std::uint8_t stored) {
  const int value = ~stored & 0xFF;
  const auto level = [](int bits, int most) { return static_cast<std::uint32_t>(bits * 255 / most); };
  return 0xFF000000u | (level(value >> 5, 7) << 16) | (level((value >> 2) & 7, 7) << 8) | level(value & 3, 3);
}

} // namespace

void ColourAdapter::power_on() {
  palette_ = 1;
  time_ = 0;
}

void ColourAdapter::next_frame(Picture picture) {
  const std::uint8_t list = picture[kPaletteList];
  if ((list & kListChanged) != 0) {
    palette_ = 1;
    time_ = 1;
  }
  if (time_ > 1) {
    --time_;
    return;
  }
  // The next of the list, from the third palette down to the first; the list's bit 2 is the first palette.
  int candidate = palette_;
  for (int tries = 0; tries < kPalettes; ++tries) {
    candidate = candidate == 1 ? kPalettes : candidate - 1;
    if (((list << candidate) & 8) != 0) {
      palette_ = candidate;
      time_ = picture[kTimes[static_cast<std::size_t>(candidate)]];
      return;
    }
  }
}

std::uint32_t ColourAdapter::margin(Picture picture) const {
  return colour_of(picture[static_cast<std::size_t>(palette_) * kRowBytes]);
}

void ColourAdapter::draw_row(Picture picture, int row, std::uint32_t* dots) const {
  const Elements elements = elements_of(picture[kElementSize]);
  const std::uint32_t border = margin(picture);
  if (row < elements.first_picture_row() || row >= kRows) {
    for (int dot = 0; dot < kRowBytes * 8; ++dot) {
      dots[dot] = border;
    }
    return;
  }
  const int colour_row = elements.first_colour_row() + (row - elements.first_picture_row()) / elements.height;
  const auto palette = picture.subspan(static_cast<std::size_t>(palette_) * kRowBytes, kRowBytes);
  const auto colours = picture.subspan(static_cast<std::size_t>(colour_row) * kRowBytes, kRowBytes);
  const auto line = picture.subspan(static_cast<std::size_t>(row) * kRowBytes, kRowBytes);
  // 42 elements of six dots leave four dots at the left, which the first byte's second half colours.
  const int first_nibble = elements.width == 6 ? 1 : 0;
  const int first_width = elements.width == 6 ? 4 : elements.width;
  for (int dot = 0; dot < kRowBytes * 8; ++dot) {
    const int element = dot < first_width ? 0 : 1 + (dot - first_width) / elements.width;
    const int nibble = first_nibble + element;
    const std::uint8_t pair = colours[static_cast<std::size_t>(nibble / 2)];
    const int colour = (nibble & 1) == 0 ? pair >> 4 : pair & 0x0F;
    const bool lit = ((line[static_cast<std::size_t>(dot / 8)] << (dot % 8)) & 0x80) != 0;
    dots[dot] = colour_of(palette[static_cast<std::size_t>(colour + (lit ? kForeground : 0))]);
  }
}

void ColourAdapter::sync_state(emu::StateArchive& archive) {
  archive.section("colour_adapter", 1, [&] {
    archive.sync("palette", palette_);
    archive.sync("time", time_);
  });
}

} // namespace vitrine::cores::primo
