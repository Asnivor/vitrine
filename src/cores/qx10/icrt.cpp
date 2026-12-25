// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/qx10/icrt.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::qx10 {
namespace {

constexpr std::int64_t kCpuHz = 3'993'600;
constexpr std::int64_t kDotHz =
    15'974'400; // the machine's crystal: only so do the ROM's tables give an IBM monitor 15.6 kHz
constexpr std::uint32_t kBlack = 0xFF000000;

// The mode port's bits.
constexpr std::uint8_t kWideText = 0x01; // 80 characters
constexpr std::uint8_t kGraphics = 0x02;
constexpr std::uint8_t kNoColour = 0x04;
constexpr std::uint8_t kEnabled = 0x08;
constexpr std::uint8_t kTwoColours = 0x10; // 640 dots
constexpr std::uint8_t kBlinking = 0x20;

// What the ROM writes to port 3CE for IBM's monitor; for Epson's it writes 06.
constexpr std::uint8_t kShortCharacters = 0x20;

constexpr std::array<std::uint32_t, 16> kColours = {
    0xFF000000, 0xFF0000AA, 0xFF00AA00, 0xFF00AAAA, 0xFFAA0000, 0xFFAA00AA, 0xFFAA5500, 0xFFAAAAAA,
    0xFF555555, 0xFF5555FF, 0xFF55FF55, 0xFF55FFFF, 0xFFFF5555, 0xFFFF55FF, 0xFFFFFF55, 0xFFFFFFFF,
};

} // namespace

EmulationBoard::EmulationBoard(bool colour_monitor, std::vector<std::uint8_t> font)
    : colour_monitor_(colour_monitor), font_(std::move(font)) {
  font_.resize(kFontSize);
  pixels_.assign(static_cast<std::size_t>(kWidth) * kHeight, kBlack);
  set_phosphor(0xFFFFFFFF);
}

void EmulationBoard::reset() {
  crtc_.reset();
  mode_ = 0;
  palette_ = 0;
  lines_ = 0;
  shown_ = false;
  monochrome_card_ = false;
}

void EmulationBoard::set_phosphor(std::uint32_t bright) {
  if (colour_monitor_) {
    ink_ = kColours;
    return;
  }
  // A shade for each colour by the light it has; nothing says how the board weighs them.
  for (std::size_t i = 0; i < ink_.size(); ++i) {
    const auto colour = kColours[i];
    const auto light = ((colour >> 16 & 0xFF) * 30 + (colour >> 8 & 0xFF) * 59 + (colour & 0xFF) * 11) / 100;
    std::uint32_t shade = kBlack;
    for (int shift = 0; shift < 24; shift += 8) {
      shade |= ((bright >> shift & 0xFF) * light / 0xFF) << shift;
    }
    ink_[i] = shade;
  }
}

// ---- the ports ----

std::uint8_t EmulationBoard::read(int port, std::int64_t time) const {
  switch (port) {
  case 0x3B5:
  case 0x3D5:
    return crtc_.read();
  case 0x3BA:
  case 0x3DA: {
    const auto dot = (time - line_at_) * kDotHz / kCpuHz;
    const int character = (mode_ & (kWideText | kGraphics)) == kWideText || monochrome_card() ? 8 : 16;
    const bool in_line = dot < std::int64_t{crtc_.columns()} * character;
    const bool in_picture = line_ < crtc_.rows() * crtc_.lines();
    const bool sync = line_ >= crtc_.sync_line() && line_ < crtc_.sync_line() + 16;
    return static_cast<std::uint8_t>(0xF0 | (in_line && in_picture ? 0 : 1) | (sync ? 8 : 0));
  }
  default:
    return 0xFF;
  }
}

void EmulationBoard::write(int port, std::uint8_t value) {
  switch (port) {
  case 0x3B4:
  case 0x3D4:
    crtc_.select(value);
    break;
  case 0x3B5:
  case 0x3D5:
    crtc_.write(value);
    break;
  case 0x3B8:
  case 0x3D8:
    mode_ = value;
    monochrome_card_ = port == 0x3B8;
    break;
  case 0x3D9:
    palette_ = value;
    break;
  case 0x3CE:
    lines_ = value;
    break;
  case 0x3CF:
    shown_ = (value & 0x80) != 0;
    break; // the ROM writes E0 and 00
  default:
    break;
  }
}

// ---- the raster ----

int EmulationBoard::dots_per_line() const {
  const int character = (mode_ & (kWideText | kGraphics)) == kWideText || monochrome_card() ? 8 : 16;
  return std::max(crtc_.line_length() * character, 400);
}
int EmulationBoard::frame_lines() const { return std::max(crtc_.frame_lines(), 100); }

Rational EmulationBoard::refresh_rate() const {
  return Rational{static_cast<std::uint64_t>(kDotHz),
                  static_cast<std::uint64_t>(dots_per_line()) * static_cast<std::uint64_t>(frame_lines())};
}

bool EmulationBoard::run_to(std::int64_t time) {
  frame_done_ = false;
  while (next_line_at_ <= time) {
    line_at_ = next_line_at_;
    start_line();
    line_fraction_ += dots_per_line() * kCpuHz;
    next_line_at_ += line_fraction_ / kDotHz;
    line_fraction_ %= kDotHz;
  }
  return frame_done_;
}

void EmulationBoard::start_line() {
  if (++line_ >= frame_lines()) {
    line_ = 0;
    ++fields_;
    crtc_.end_frame();
    frame_done_ = true;
  }
  if (!colour_monitor_) {
    if (line_ < kHeight) {
      draw_line(line_);
    }
  } else if (line_ < kHeight / 2) {
    draw_line(line_);
  }
}

void EmulationBoard::draw_line(int y) {
  const int shown_y = colour_monitor_ ? 2 * y : y;
  const auto out = std::span(pixels_).subspan(static_cast<std::size_t>(shown_y) * kWidth, kWidth);
  const int row = y / crtc_.lines();
  const int line = y % crtc_.lines();
  std::ranges::fill(out, kBlack);
  if (row < crtc_.rows() && (mode_ & kEnabled) != 0) {
    if ((mode_ & kGraphics) != 0 && !monochrome_card()) {
      draw_image(out, row, line);
    } else {
      draw_text(out, row, line);
    }
  }
  if (colour_monitor_) {
    std::ranges::copy(out, pixels_.begin() + static_cast<std::ptrdiff_t>(shown_y + 1) * kWidth);
  }
}

// The ROM holds each character twice: in 16 lines, the upper eight of all of them first, and in eight.
std::uint8_t EmulationBoard::glyph(std::uint8_t character, int line) const {
  const std::size_t at = std::size_t{character} * 8 + static_cast<std::size_t>(line & 7);
  if ((lines_ & kShortCharacters) != 0) {
    return font_[0x1000 + at];
  }
  return font_[at + ((line & 8) != 0 ? 0x800 : 0)];
}

void EmulationBoard::draw_text(std::span<std::uint32_t> out, int row, int line) const {
  const bool wide = (mode_ & kWideText) != 0 || monochrome_card();
  const int dot = wide ? 1 : 2;
  const int columns = std::min(crtc_.columns(), wide ? 80 : 40);
  const int cursor = crtc_.cursor_on_line(line) && (fields_ & 8) != 0 ? crtc_.cursor() : -1;
  const bool dark = (fields_ & 16) != 0;
  auto at = out.begin();
  for (int x = 0; x < columns; ++x) {
    const int address = (crtc_.start() + row * crtc_.columns() + x) & 0x3FFF;
    const auto place = static_cast<std::size_t>(address * 2) & (kMemorySize - 1);
    const auto attribute = memory_[place + 1];
    int back = attribute >> 4;
    int front = attribute & 0x0F;
    auto dots = glyph(memory_[place], line);
    if ((mode_ & kBlinking) != 0) {
      if ((back & 8) != 0 && dark) {
        dots = 0;
      }
      back &= 7;
    }
    if (monochrome_card()) {
      const int intensity = front & 8;
      const bool reverse = (attribute & 0x77) == 0x70;
      const bool hidden = (attribute & 0x77) == 0;
      if ((attribute & 0x07) == 1 && line == crtc_.lines() - 2) {
        dots = 0xFF;
      }
      back = reverse ? 7 : 0;
      front = hidden || reverse ? intensity : 7 | intensity;
    }
    if (address == cursor) {
      dots = 0xFF;
    }
    for (int bit = 7; bit >= 0; --bit) {
      const auto colour = ink_[static_cast<std::size_t>((dots >> bit & 1) != 0 ? front : back)];
      at = std::fill_n(at, dot, colour);
    }
  }
}

void EmulationBoard::draw_image(std::span<std::uint32_t> out, int row, int line) const {
  // Epson's monitor shows each line twice, for which a row has four.
  const int half = crtc_.lines() > 2 ? line >> 1 & 1 : line & 1;
  const bool two = (mode_ & kTwoColours) != 0;
  std::array<std::uint32_t, 4> inks{};
  if (two) {
    inks[1] = ink_[palette_ & 0x0F];
  } else {
    const int bright = (palette_ & 0x10) != 0 ? 8 : 0;
    const std::array<int, 3> three = (mode_ & kNoColour) != 0 ? std::array{3, 4, 7}
                                     : (palette_ & 0x20) != 0 ? std::array{3, 5, 7}
                                                              : std::array{2, 4, 6};
    inks[0] = ink_[palette_ & 0x0F];
    for (std::size_t i = 0; i < three.size(); ++i) {
      inks[i + 1] = ink_[static_cast<std::size_t>(three[i] | bright)];
    }
  }
  if (two) {
    inks[0] = ink_[0];
  }
  auto at = out.begin();
  const int columns = std::min(crtc_.columns(), 40);
  for (int x = 0; x < columns * 2; ++x) {
    const auto word = static_cast<std::size_t>(crtc_.start() + row * crtc_.columns() + x / 2) & 0xFFF;
    const auto place = static_cast<std::size_t>(half) * 0x2000 + word * 2 + static_cast<std::size_t>(x & 1);
    const auto value = memory_[place];
    if (two) {
      for (int bit = 7; bit >= 0; --bit) {
        *at++ = inks[value >> bit & 1];
      }
    } else {
      for (int bit = 6; bit >= 0; bit -= 2) {
        at = std::fill_n(at, 2, inks[value >> bit & 3]);
      }
    }
  }
}

std::uint32_t EmulationBoard::border() const {
  const bool text = (mode_ & kGraphics) == 0;
  return colour_monitor_ && !monochrome_card() && (text || (mode_ & kTwoColours) == 0) && (mode_ & kEnabled) != 0
             ? ink_[palette_ & 0x0F]
             : kBlack;
}

void EmulationBoard::sync_state(emu::StateArchive& archive) {
  archive.section("icrt", 1, [&] {
    crtc_.sync_state(archive);
    archive.sync("mode", mode_);
    archive.sync("palette", palette_);
    archive.sync("lines", lines_);
    archive.sync("shown", shown_);
    archive.sync("monochrome_card", monochrome_card_);
    archive.sync("line", line_);
    archive.sync("line_at", line_at_);
    archive.sync("next_line_at", next_line_at_);
    archive.sync("line_fraction", line_fraction_);
    archive.sync("fields", fields_);
    archive.sync_array("memory", std::span(memory_));
  });
}

} // namespace vitrine::cores::qx10
