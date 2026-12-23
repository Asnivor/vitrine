// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From Fred Jan Kraan's notes and dumps of the CT-80's boards (https://electrickery.nl/comp/aster/) and the boot ROM.

#include "cores/trs80/aster_video.h"

#include <algorithm>

namespace vitrine::cores::trs80 {

namespace {

constexpr std::uint32_t kWhite = 0xFFFFFFFF;
constexpr std::uint32_t kBlack = 0xFF000000;
constexpr int kCellWidth = 8;
constexpr int kGlyphBytes = 16;
constexpr std::size_t kCharacterSetBytes = 0x1000;
constexpr int kVideoRamMask = 0x7FF;

enum Register : std::size_t {
  kHorizontalTotal = 0,
  kColumns = 1,
  kRows = 6,
  kLastLine = 9,
  kCursorStart = 10,
  kCursorEnd = 11,
  kStartHigh = 12,
  kStartLow = 13,
  kCursorHigh = 14,
  kCursorLow = 15,
};

} // namespace

AsterVideo::AsterVideo(std::span<const std::uint8_t> characters) : characters_(characters) { reset(); }

void AsterVideo::reset() {
  // the boot ROM's 64 x 16, until it writes the same
  registers_ = {95, 64, 71, 14, 25, 2, 18, 22, 0, 11, 32, 11, 3, 0xC0, 4, 0};
  selected_ = 0;
  eighty_ = false;
  deglitcher_ = false;
  frame_ = 0;
}

void AsterVideo::select(std::uint8_t value) {
  selected_ = value & 0x0F;
  if ((value & 0x10) != 0) {
    eighty_ = true;
  } else if ((value & 0x20) != 0) {
    eighty_ = false;
  }
  if ((value & 0x40) != 0) {
    deglitcher_ = true;
  } else if ((value & 0x80) != 0) {
    deglitcher_ = false;
  }
}

void AsterVideo::write(std::uint8_t value) {
  // the bits a 6845 has of each register
  static constexpr std::array<std::uint8_t, 16> kBits = {0xFF, 0xFF, 0xFF, 0x0F, 0x7F, 0x1F, 0x7F, 0x7F,
                                                         0x03, 0x1F, 0x7F, 0x1F, 0x3F, 0xFF, 0x3F, 0xFF};
  registers_[selected_] = static_cast<std::uint8_t>(value & kBits[selected_]);
}

std::uint8_t AsterVideo::read() const {
  return selected_ == kCursorHigh || selected_ == kCursorLow ? registers_[selected_] : 0;
}

int AsterVideo::width() const {
  const int columns = (registers_[kHorizontalTotal] + 1) * 3 / 4;
  return std::clamp(columns, 1, kMaxWidth / kCellWidth) * kCellWidth;
}

bool AsterVideo::cursor_shown() const {
  switch ((registers_[kCursorStart] >> 5) & 3) {
  case 0:
    return true;
  case 1:
    return false;
  case 2:
    return (frame_ & 8) != 0;
  default:
    return (frame_ & 16) != 0;
  }
}

void AsterVideo::render(std::span<const std::uint8_t> ram, bool wide, std::uint32_t* out) const {
  const int width = this->width();
  const int columns = std::min<int>(registers_[kColumns], width / kCellWidth);
  const int lines = registers_[kLastLine] + 1;
  const int left = (width / kCellWidth - columns) / 2 * kCellWidth;
  const int top = std::max(0, (kHeight - registers_[kRows] * lines) / 2);
  const int start = registers_[kStartHigh] << 8 | registers_[kStartLow];
  const int cursor = cursor_shown() ? registers_[kCursorHigh] << 8 | registers_[kCursorLow] : -1;
  const int cursor_first = registers_[kCursorStart] & 0x1F;
  const auto characters = characters_.subspan(eighty_ ? 0 : kCharacterSetBytes, kCharacterSetBytes);

  std::fill_n(out, static_cast<std::size_t>(width) * kHeight, kBlack);
  for (int row = 0; row < registers_[kRows]; ++row) {
    for (int line = 0; line < lines; ++line) {
      const int y = top + row * lines + line;
      if (y >= kHeight) {
        return;
      }
      std::uint32_t* pixel = out + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + left;
      for (int column = 0; column < columns; column += wide ? 2 : 1) {
        const int address = start + row * registers_[kColumns] + column;
        const auto code = ram[static_cast<std::size_t>(address & kVideoRamMask)];
        int dots = characters[static_cast<std::size_t>(code * kGlyphBytes + (line & 0x0F))];
        if (address == cursor && line >= cursor_first && line <= registers_[kCursorEnd]) {
          dots ^= 0xFF;
        }
        for (int bit = kCellWidth - 1; bit >= 0; --bit) {
          const auto colour = (dots & (1 << bit)) != 0 ? kWhite : kBlack;
          *pixel++ = colour;
          if (wide) {
            *pixel++ = colour;
          }
        }
      }
    }
  }
}

std::int64_t AsterVideo::wait(std::int64_t time, std::int64_t frame_length) const {
  if (!deglitcher_ || time < 0) {
    return 0;
  }
  const std::int64_t line_characters = registers_[kHorizontalTotal] + 1;
  const auto frame_characters = line_characters * kLines;
  const auto character = time * frame_characters / frame_length;
  const auto line = character / line_characters;
  const auto column = character % line_characters;
  if (line >= static_cast<std::int64_t>(registers_[kRows]) * (registers_[kLastLine] + 1) ||
      column >= registers_[kColumns]) {
    return 0;
  }
  return (registers_[kColumns] - column) * frame_length / frame_characters + 1;
}

void AsterVideo::sync_state(emu::StateArchive& ar) {
  ar.section("aster_video", 1, [&] {
    ar.sync_array("registers", std::span(registers_));
    ar.sync("selected", selected_);
    ar.sync("eighty", eighty_);
    ar.sync("deglitcher", deglitcher_);
    ar.sync("frame", frame_);
  });
}

} // namespace vitrine::cores::trs80
