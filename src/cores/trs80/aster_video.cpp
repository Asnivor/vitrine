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

} // namespace

AsterVideo::AsterVideo(std::span<const std::uint8_t> characters) : characters_(characters) { reset(); }

void AsterVideo::reset() {
  // the boot ROM's 64 x 16, until it writes the same
  crtc_.load({95, 64, 71, 14, 25, 2, 18, 22, 0, 11, 32, 11, 3, 0xC0, 4, 0});
  eighty_ = false;
  deglitcher_ = false;
}

void AsterVideo::select(std::uint8_t value) {
  crtc_.select(static_cast<std::uint8_t>(value & 0x0F));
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

void AsterVideo::write(std::uint8_t value) { crtc_.write(value); }

std::uint8_t AsterVideo::read() const { return crtc_.read(); }

int AsterVideo::width() const {
  const int columns = crtc_.line_length() * 3 / 4;
  return std::clamp(columns, 1, kMaxWidth / kCellWidth) * kCellWidth;
}

void AsterVideo::render(std::span<const std::uint8_t> ram, bool wide, std::uint32_t* out) const {
  const int width = this->width();
  const int columns = std::min(crtc_.columns(), width / kCellWidth);
  const int lines = crtc_.lines();
  const int left = (width / kCellWidth - columns) / 2 * kCellWidth;
  const int top = std::max(0, (kHeight - crtc_.rows() * lines) / 2);
  const int cursor = crtc_.cursor();
  const auto characters = characters_.subspan(eighty_ ? 0 : kCharacterSetBytes, kCharacterSetBytes);

  std::fill_n(out, static_cast<std::size_t>(width) * kHeight, kBlack);
  for (int row = 0; row < crtc_.rows(); ++row) {
    for (int line = 0; line < lines; ++line) {
      const int y = top + row * lines + line;
      if (y >= kHeight) {
        return;
      }
      std::uint32_t* pixel = out + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + left;
      for (int column = 0; column < columns; column += wide ? 2 : 1) {
        const int address = crtc_.start() + row * crtc_.columns() + column;
        const auto code = ram[static_cast<std::size_t>(address & kVideoRamMask)];
        int dots = characters[static_cast<std::size_t>(code * kGlyphBytes + (line & 0x0F))];
        if (address == cursor && crtc_.cursor_on_line(line)) {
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
  const std::int64_t frame_characters = static_cast<std::int64_t>(crtc_.line_length()) * kLines;
  const int left = crtc_.display_left(time * frame_characters / frame_length);
  return left == 0 ? 0 : left * frame_length / frame_characters + 1;
}

void AsterVideo::sync_state(emu::StateArchive& ar) {
  ar.section("aster_video", 1, [&] {
    crtc_.sync_state(ar);
    ar.sync("eighty", eighty_);
    ar.sync("deglitcher", deglitcher_);
  });
}

} // namespace vitrine::cores::trs80
