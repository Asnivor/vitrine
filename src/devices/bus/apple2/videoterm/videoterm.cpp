// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/bus/apple2/videoterm/videoterm.h"

#include <algorithm>
#include <span>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr int kDots = 9;
constexpr int kFontRows = 16;
constexpr std::uint32_t kBlack = 0xFF000000;

// The 6845's registers that the picture depends on.
constexpr std::size_t kColumns = 1;
constexpr std::size_t kRows = 6;
constexpr std::size_t kLastLine = 9;
constexpr std::size_t kCursorStart = 10;
constexpr std::size_t kCursorEnd = 11;
constexpr std::size_t kStart = 12;
constexpr std::size_t kCursor = 14;
constexpr std::size_t kLightPen = 16;

} // namespace

Videoterm::Videoterm(std::vector<std::uint8_t> rom, std::vector<std::uint8_t> font)
    : rom_(std::move(rom)), font_(std::move(font)) {
  rom_.resize(kRomBytes, 0xFF);
  font_.resize(kFontBytes, 0);
  image_.fill(kBlack);
}

void Videoterm::reset() { open_ = false; }

int Videoterm::peek_port(unsigned port) const {
  // Of the 6845's registers only the cursor's place and the light pen's can be read.
  if ((port & 1) == 0 || crtc_index_ < kCursor || crtc_index_ >= kLightPen + 2) {
    return -1;
  }
  return crtc_[crtc_index_];
}

int Videoterm::read_port(unsigned port) {
  bank_ = static_cast<std::uint8_t>(port >> 2 & 3);
  return peek_port(port);
}

void Videoterm::write_port(unsigned port, std::uint8_t value) {
  bank_ = static_cast<std::uint8_t>(port >> 2 & 3);
  if ((port & 1) == 0) {
    crtc_index_ = value & 31;
  } else if (crtc_index_ < kLightPen) {
    crtc_[crtc_index_] = value;
  }
}

int Videoterm::peek_expansion(unsigned offset) const {
  if (!open_) {
    return -1;
  }
  if (offset < kExpansionRam) {
    return rom_[offset];
  }
  return offset < kExpansionRam + kWindow ? ram_[ram_at(offset)] : -1;
}

void Videoterm::write_expansion(unsigned offset, std::uint8_t value) {
  if (open_ && offset >= kExpansionRam && offset < kExpansionRam + kWindow) {
    ram_[ram_at(offset)] = value;
  }
}

bool Videoterm::cursor_shows() const {
  switch (crtc_[kCursorStart] >> 5 & 3) {
  case 0:
    return true;
  case 1:
    return false;
  case 2:
    return (frames_ & 8) != 0;
  default:
    return (frames_ & 16) != 0;
  }
}

void Videoterm::end_frame(bool draw, std::uint32_t colour) {
  ++frames_;
  if (draw) {
    draw_screen(colour);
  }
}

void Videoterm::draw_screen(std::uint32_t colour) {
  image_.fill(kBlack);
  const int columns = std::min<int>(crtc_[kColumns], kWidth / kDots);
  const int lines = (crtc_[kLastLine] & 31) + 1;
  const int rows = std::min<int>(crtc_[kRows] & 127, kHeight / lines);
  const int left = (kWidth - columns * kDots) / 2;
  const int top = (kHeight - rows * lines) / 2;
  const unsigned start = (crtc_[kStart] & 0x3FU) << 8 | crtc_[kStart + 1];
  const unsigned cursor = (crtc_[kCursor] & 0x3FU) << 8 | crtc_[kCursor + 1];
  const bool cursor_on = cursor_shows();
  for (int line = 0; line < rows * lines; ++line) {
    const int row_line = line % lines;
    const bool cursor_line =
        cursor_on && row_line >= (crtc_[kCursorStart] & 31) && row_line <= (crtc_[kCursorEnd] & 31);
    const unsigned first = start + static_cast<unsigned>(line / lines * columns);
    auto* pixel = &image_[static_cast<std::size_t>((top + line) * kWidth + left)];
    for (unsigned column = 0; column < static_cast<unsigned>(columns); ++column) {
      const unsigned address = first + column;
      const std::uint8_t code = ram_[address & 0x7FF];
      const unsigned dots = font_[(code & 0x7FU) * kFontRows + static_cast<unsigned>(row_line & 15)];
      // Characters from 80 on are the second ROM's, where the usual one has the first's in inverse.
      const bool inverse = ((code & 0x80) != 0) != (cursor_line && address == cursor);
      for (int dot = 0; dot < kDots; ++dot) {
        const bool lit = (dots >> std::max(7 - dot, 0) & 1) != 0;
        *pixel++ = lit != inverse ? colour : kBlack;
      }
    }
  }
}

void Videoterm::sync_state(emu::StateArchive& archive) {
  archive.section("Videoterm", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync_array("crtc", std::span(crtc_));
    archive.sync("crtc_index", crtc_index_);
    archive.sync("bank", bank_);
    archive.sync("frames", frames_);
    archive.sync("open", open_);
    if (archive.is_reading() && (crtc_index_ > 31 || bank_ > 3)) {
      throw emu::StateError("Videoterm register out of range");
    }
  });
}

} // namespace vitrine::devices
