// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/svi/text_card.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::svi {
namespace {

constexpr std::uint32_t kDark = 0xFF000000;
constexpr int kColumnWidth = 8;

} // namespace

TextCard::TextCard(std::vector<std::uint8_t> characters)
    : characters_(std::move(characters)), pixels_(static_cast<std::size_t>(kWidth) * kHeight, kDark) {
  characters_.resize(kRomSize);
}

void TextCard::power_on() {
  memory_.fill(0xFF);
  reset();
}

void TextCard::reset() {
  crtc_.reset();
  memory_on_ = false;
}

void TextCard::write_port(std::uint8_t port, std::uint8_t value) {
  switch (port) {
  case 0x50:
    crtc_.select(value);
    break;
  case 0x51:
    crtc_.write(value);
    break;
  case 0x58:
    memory_on_ = (value & 1) != 0;
    break;
  default:
    break;
  }
}

void TextCard::end_frame(bool draw) {
  if (draw) {
    std::ranges::fill(pixels_, kDark);
    const int columns = std::min(crtc_.columns(), kWidth / kColumnWidth);
    const int lines = crtc_.lines();
    const int left = (kWidth - columns * kColumnWidth) / 2;
    const int top = std::max(0, (kHeight - crtc_.rows() * lines) / 2);
    const int cursor = crtc_.cursor();
    for (int y = 0; y < crtc_.rows() * lines && top + y < kHeight; ++y) {
      const int line = y % lines;
      auto* out = &pixels_[static_cast<std::size_t>((top + y) * kWidth + left)];
      for (int column = 0; column < columns; ++column) {
        const int address = crtc_.start() + y / lines * crtc_.columns() + column;
        unsigned dots = 0xFF; // the cursor
        if (address != cursor || !crtc_.cursor_on_line(line)) {
          const auto character = memory_[static_cast<std::size_t>(address & 0x7FF)];
          dots = characters_[static_cast<std::size_t>(character << 4 | (line & 15))];
        }
        for (int dot = 0; dot < kColumnWidth; ++dot) {
          *out++ = (dots << dot & 0x80) != 0 ? lit_ : kDark;
        }
      }
    }
  }
  crtc_.end_frame();
}

void TextCard::sync_state(emu::StateArchive& archive) {
  archive.section("sv806", 1, [&] {
    crtc_.sync_state(archive);
    archive.sync("memory_on", memory_on_);
    archive.sync_array("memory", std::span(memory_));
  });
}

} // namespace vitrine::cores::svi
