// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The registers' values come from the monitor ROMs' tables; the colours, the attributes and the graphics board's
// addresses from MAME's driver (src/mame/triumph/alphatro.cpp, BSD-3-Clause, Robbbert and Dirk Best).

#include "cores/alphatronic/video.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::alphatronic {
namespace {

// The attribute of a character.
constexpr int kBackgroundShift = 3;
constexpr std::uint8_t kColourBits = 0x07;
constexpr std::uint8_t kFlash = 0x40;
constexpr std::uint8_t kReverse = 0x80;
constexpr std::size_t kColourOffset = 0x800;
constexpr std::uint8_t kFlashPhase = 0x10; // of the frames counted

constexpr int kCharacterDots = 8;
constexpr int kCharacterLines = 16; // in the ROM

// The graphics board: two points to a byte, the first in the high half of one and the second in the low half of the
// next.
constexpr int kGraphicsStart = 0x1D92;
constexpr int kGraphicsLine = 228;
constexpr int kGraphicsPoints = 320;

constexpr std::uint8_t kAmber = 8;
constexpr std::array<std::uint32_t, 9> kPalette = {0xFF000000, 0xFF0000FF, 0xFFFF0000, 0xFFFF00FF, 0xFF00FF00,
                                                   0xFF00FFFF, 0xFFFFFF00, 0xFFFFFFFF, 0xFFF7AA00};

} // namespace

struct Video::Shape {
  int frame_cycles;
  int lines;          // of a frame
  int height;         // of the picture
  int virtual_height; // for a virtual width of 640 on a 4:3 monitor
};

// 80 columns of 0.5 us are 127 characters a line, and 314 or 271 lines a frame; the BiCom board's clock of 14.31818 MHz
// makes them 114 and 312. (40 columns make frames of nearly the same length: they get this one here.)
const Video::Shape& Video::shape_of(Standard standard) {
  static constexpr Shape kPal{79'756, 314, 240, 521};
  static constexpr Shape kNtsc{68'834, 271, 216, 562};
  static constexpr Shape kBicom{79'492, 312, 264, 513};
  switch (standard) {
  case Standard::kNtsc:
    return kNtsc;
  case Standard::kBicom:
    return kBicom;
  default:
    return kPal;
  }
}

int Video::frame_cycles(Standard standard) { return shape_of(standard).frame_cycles; }

Video::Video(Standard standard)
    : shape_(shape_of(standard)), has_graphics_(standard == Standard::kBicom),
      graphics_(has_graphics_ ? kGraphicsSize : 0),
      picture_(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(shape_.height), kPalette[0]) {}

void Video::set_characters(std::span<const std::uint8_t> rom) {
  std::copy_n(rom.begin(), std::min(rom.size(), characters_.size()), characters_.begin());
}

void Video::power_on() {
  memory_.fill(0);
  std::ranges::fill(graphics_, std::uint8_t{0});
  graphics_address_ = 0;
  frame_ = 0;
  reset();
}

void Video::reset() {
  crtc_.reset();
  graphics_on_ = 0;
  eighty_ = false;
  blank_ = false;
}

void Video::set_columns(int now, bool eighty, bool blank) {
  run_until(now);
  eighty_ = eighty;
  blank_ = blank;
}

void Video::write_register(int now, std::uint8_t value) {
  run_until(now);
  crtc_.write(value);
}

void Video::write(int now, std::uint16_t address, std::uint8_t value) {
  run_until(now);
  memory_[address & (kMemorySize - 1)] = value;
}

void Video::write_graphics(int now, int reg, std::uint8_t value) {
  if (!has_graphics_) {
    return;
  }
  run_until(now);
  switch (reg & 3) {
  case 0:
    graphics_[graphics_address_] = value;
    break;
  case 1:
    graphics_address_ = static_cast<std::uint16_t>((graphics_address_ & 0xFF00) | value);
    break;
  case 2:
    graphics_address_ = static_cast<std::uint16_t>((graphics_address_ & 0x00FF) | value << 8);
    break;
  default:
    graphics_on_ = value;
    break;
  }
}

std::uint8_t Video::read_graphics(int reg) const {
  if (!has_graphics_) {
    return 0xFF;
  }
  switch (reg & 3) {
  case 0:
    return graphics_[graphics_address_];
  case 1:
    return static_cast<std::uint8_t>(graphics_address_ & 0xFF);
  case 2:
    return static_cast<std::uint8_t>(graphics_address_ >> 8);
  default:
    return graphics_on_;
  }
}

bool Video::displaying(int now) const {
  const std::int64_t place = static_cast<std::int64_t>(now) * shape_.lines;
  const std::int64_t line = place / shape_.frame_cycles;
  const std::int64_t within = place % shape_.frame_cycles;
  return crtc_.displaying(line * crtc_.line_length() + within * crtc_.line_length() / shape_.frame_cycles);
}

bool Video::vertical_sync(int now) const {
  constexpr int kSyncLines = 5; // the high half of register 3 in every table of the ROMs
  const auto line = static_cast<int>(static_cast<std::int64_t>(now) * shape_.lines / shape_.frame_cycles);
  const int first = crtc_.sync_line();
  return first > 0 && line >= first && line < first + kSyncLines;
}

void Video::run_until(int now) {
  const auto target =
      std::min(static_cast<int>(static_cast<std::int64_t>(now) * shape_.lines / shape_.frame_cycles) + 1, shape_.height);
  while (line_ < target) {
    if (render_) {
      draw_line(line_);
    }
    ++line_;
  }
}

void Video::draw_line(int line) {
  std::uint32_t* const out = picture_.data() + static_cast<std::ptrdiff_t>(line) * kWidth;
  std::fill_n(out, kWidth, kPalette[0]);
  const int rows = crtc_.rows();
  const int row = line / crtc_.lines();
  const int row_line = line % crtc_.lines();
  if (blank_ || row >= rows) {
    return;
  }
  const int dot_width = eighty_ ? 1 : 2;
  const int columns = std::min(crtc_.columns(), kWidth / (kCharacterDots * dot_width));
  const int start = crtc_.start() + row * crtc_.columns();
  const bool graphics = has_graphics_ && graphics_on_ != 0;
  std::array<std::uint8_t, kWidth> dots{};
  for (int column = 0; column < columns; ++column) {
    const auto address = static_cast<std::size_t>((start + column) & (kColourOffset - 1));
    const std::uint8_t attribute = memory_[address | kColourOffset];
    std::uint8_t code = memory_[address];
    std::uint8_t ink = amber_ ? kAmber : static_cast<std::uint8_t>(attribute & kColourBits);
    std::uint8_t paper = amber_ ? std::uint8_t{0} : static_cast<std::uint8_t>(attribute >> kBackgroundShift & kColourBits);
    bool inverted = crtc_.cursor() == start + column && crtc_.cursor_on_line(row_line);
    if ((attribute & kReverse) != 0) {
      inverted = !inverted;
      code &= 0x7F;
    }
    if ((attribute & kFlash) != 0 && (frame_ & kFlashPhase) != 0) {
      inverted = !inverted;
    }
    if (inverted) {
      std::swap(ink, paper);
    }
    const std::uint8_t pattern =
        characters_[static_cast<std::size_t>(code * kCharacterLines + (row_line & (kCharacterLines - 1)))];
    for (int dot = 0; dot < kCharacterDots; ++dot) {
      const std::uint8_t colour = (pattern << dot & 0x80) != 0 ? ink : paper;
      std::fill_n(dots.begin() + (column * kCharacterDots + dot) * dot_width, dot_width, colour);
    }
  }
  std::fill(dots.begin() + columns * kCharacterDots * dot_width, dots.end(), std::uint8_t{0});
  if (graphics) {
    const int base = kGraphicsStart + line * kGraphicsLine;
    for (int point = 0; point < kGraphicsPoints; ++point) {
      const bool second = (point & 1) != 0;
      const std::uint8_t pair = graphics_[static_cast<std::size_t>((base + point / 2 + (second ? 1 : 0)) & 0xFFFF)];
      auto colour = static_cast<std::uint8_t>((second ? pair : pair >> 4) & kColourBits);
      if (amber_ && colour != 0) {
        colour = kAmber;
      }
      dots[static_cast<std::size_t>(point * 2)] ^= colour;
      dots[static_cast<std::size_t>(point * 2 + 1)] ^= colour;
    }
  }
  std::ranges::transform(dots, out, [](std::uint8_t dot) { return kPalette[dot]; });
}

void Video::end_frame() {
  run_until(shape_.frame_cycles);
  line_ = 0;
  ++frame_;
  crtc_.end_frame();
}

emu::VideoView Video::view() const {
  return {.pixels = picture_.data(),
          .width = kWidth,
          .height = shape_.height,
          .pitch = kWidth,
          .virtual_width = kWidth,
          .virtual_height = shape_.virtual_height};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("alphatronic_video", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("graphics", std::span(graphics_));
    crtc_.sync_state(archive);
    archive.sync("graphics_address", graphics_address_);
    archive.sync("graphics_on", graphics_on_);
    archive.sync("frame", frame_);
    archive.sync("eighty", eighty_);
    archive.sync("blank", blank_);
    archive.sync("line", line_);
  });
}

} // namespace vitrine::cores::alphatronic
