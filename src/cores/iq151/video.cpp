// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The modules are described by ZPA's own papers (VIDEO 64, 4-151-00205-4; GRAFIK, 4-151-00342-4).

#include "cores/iq151/video.h"

#include <algorithm>

namespace vitrine::cores::iq151 {
namespace {

constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kWhite = 0xFFFFFFFFu;

constexpr int kColumns = 32;
constexpr int kWideColumns = 64;
constexpr int kNarrowCellDots = 8;
constexpr int kWideCellDots = 6;
constexpr int kCellLines = 8;
constexpr std::size_t kDotsSize = 0x4000;

// What a television shows of the picture: 52 us of the line (the picture takes 41.7) and 288 lines.
constexpr int kVisibleLines = 288;
constexpr int kTop = (kVisibleLines - kActiveLines) / 2;
constexpr int kVirtualWidth = 384; // 52 us in the square pixels of a 7.375 MHz PAL line

// VIDEO 64's font: the two highest bits of a pattern aren't dots but switch the characters' width.
constexpr std::uint8_t kEndDoubleWidth = 0x80;
constexpr std::uint8_t kStartDoubleWidth = 0x40;

} // namespace

Video::Video(bool wide, bool graphics, std::span<const std::uint8_t> font)
    : wide_(wide), graphics_(graphics), font_(font.begin(), font.end()), text_(wide ? 0x800 : 0x400),
      dots_(graphics ? kDotsSize : 0) {
  // Dots of 6.144 MHz (VIDEO 32), 9.216 MHz (VIDEO 64) and 12.288 MHz (GRAFIK), in pixels that fit whole into those
  // that are there.
  if (!wide) {
    text_scale_ = 2;
    dot_scale_ = 1;
    width_ = 640;
  } else if (!graphics) {
    text_scale_ = 1;
    dot_scale_ = 1;
    width_ = 480;
  } else {
    text_scale_ = 4;
    dot_scale_ = 3;
    width_ = 1920;
  }
  const int text_dots = wide ? kWideColumns * kWideCellDots : kColumns * kNarrowCellDots;
  left_ = (width_ - text_dots * text_scale_) / 2;
  framebuffer_.assign(static_cast<std::size_t>(width_) * kVisibleLines, kBlack);
  // The EPROM's outputs are inverted on their way to the shift register.
  for (std::uint8_t& pattern : font_) {
    pattern = static_cast<std::uint8_t>(~pattern);
  }
}

void Video::power_on() {
  std::ranges::fill(text_, std::uint8_t{0});
  std::ranges::fill(dots_, std::uint8_t{0});
  reset();
}

void Video::reset() {
  double_width_ = false;
  // GRAFIK's PPI is reset with its ports as inputs: resistors keep it neither selected nor shown.
  column_ = 0;
  row_ = 0;
  control_ = 0;
}

std::uint8_t Video::read_dots() const { return dots_[dot_address()]; }

void Video::write_dots(std::uint8_t value) {
  std::uint8_t& byte = dots_[dot_address()];
  if ((control_ & kWholeByte) != 0) {
    byte = value;
    return;
  }
  // the three highest bits say which dot, and the pen whether it is lit
  const auto dot = static_cast<std::uint8_t>(1 << (value >> 5));
  byte = static_cast<std::uint8_t>((control_ & kPenUp) != 0 ? byte & ~dot : byte | dot);
}

void Video::draw_until(int clock) {
  while (next_line_ < kActiveLines && next_line_ * kLineClocks < clock) {
    draw_line(next_line_);
    ++next_line_;
  }
}

std::uint32_t* Video::put(std::uint32_t* out, int bits, int count, int width) {
  for (int bit = count - 1; bit >= 0; --bit) {
    const std::uint32_t colour = ((bits >> bit) & 1) != 0 ? kWhite : kBlack;
    out = std::fill_n(out, width, colour);
  }
  return out;
}

void Video::draw_line(int line) {
  std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(line + kTop) * width_ + left_;
  if (wide_) {
    draw_wide_text(out, line);
  } else {
    draw_narrow_text(out, line);
  }
  if ((control_ & kShown) != 0) {
    draw_dots(out, line);
  }
}

void Video::draw_narrow_text(std::uint32_t* out, int line) const {
  const std::uint8_t* row = text_.data() + static_cast<std::ptrdiff_t>(line / kCellLines) * kColumns;
  for (int column = 0; column < kColumns; ++column) {
    const std::uint8_t character = row[column];
    const int pattern = font_[static_cast<std::size_t>((character & 0x7F) * kCellLines + line % kCellLines)];
    out = put(out, (character & 0x80) != 0 ? ~pattern : pattern, kNarrowCellDots, text_scale_);
  }
}

void Video::draw_wide_text(std::uint32_t* out, int line) const {
  const std::uint8_t* row = text_.data() + static_cast<std::ptrdiff_t>(line / kCellLines) * kWideColumns;
  bool twice = false;
  for (int column = 0; column < kWideColumns;) {
    // (the font has the inverse characters too)
    const std::uint8_t pattern = font_[static_cast<std::size_t>(row[column] * kCellLines + line % kCellLines)];
    // The character that ends the double width is a normal one itself, and the one that starts it too.
    if ((pattern & kEndDoubleWidth) != 0) {
      twice = false;
    }
    const int cells = twice && column + 1 < kWideColumns ? 2 : 1;
    out = put(out, pattern, kWideCellDots, text_scale_ * cells);
    column += cells;
    if (double_width_ && (pattern & kStartDoubleWidth) != 0) {
      twice = true;
    }
  }
}

void Video::draw_dots(std::uint32_t* out, int line) const {
  constexpr int kBytes = 64;
  // row 0 is at the bottom, and a byte's lowest bit on the left
  const std::uint8_t* row = dots_.data() + static_cast<std::ptrdiff_t>(kActiveLines - 1 - line) * kBytes;
  for (int index = 0; index < kBytes; ++index) {
    for (int bit = 0; bit < 8; ++bit) {
      if (((row[index] >> bit) & 1) != 0) {
        std::fill_n(out, dot_scale_, kWhite);
      }
      out += dot_scale_;
    }
  }
}

emu::VideoView Video::view() const {
  return {framebuffer_.data(), width_, kVisibleLines, width_, kVirtualWidth, kVisibleLines, 1};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("iq151_video", 1, [&] {
    archive.sync_array("text", std::span(text_));
    archive.sync_array("dots", std::span(dots_));
    archive.sync("double_width", double_width_);
    archive.sync("column", column_);
    archive.sync("row", row_);
    archive.sync("control", control_);
  });
}

} // namespace vitrine::cores::iq151
