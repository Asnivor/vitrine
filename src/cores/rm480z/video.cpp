// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/rm480z/video.h"

#include <algorithm>

namespace vitrine::cores::rm480z {
namespace {

// Port &3A.
constexpr std::uint8_t kShowGraphics = 0x02; // on a black-and-white monitor
constexpr std::uint8_t kShowText = 0x04;     // on a colour one
constexpr std::uint8_t kSecondPage = 0x08;
constexpr int kModeShift = 4;
constexpr std::uint8_t kMemoryClosed = 0x40; // the picture has the graphics' memory
constexpr std::uint8_t kSetColour = 0x80;
enum Mode { kExtraHigh = 0, kHigh = 1, kOff = 2, kMedium = 3 };

constexpr int kGraphicsLines = 192;
constexpr int kDrawnCharacters = 15'360; // where the graphics' own characters start
constexpr int kDrawnFirstColumn = 64;

constexpr std::size_t kSetSize = 0x1000; // of characters in the ROM
constexpr std::uint8_t kBlank = 0x80;
constexpr std::uint8_t kFirstWhiteBlock = 0xC0; // the blocks before these are grey

constexpr int kWhiteLevel = 255;
constexpr int kGreyLevel = 160;

// The picture's shape on a 4:3 monitor: 40 of the line's 52 us and 240 of the field's 287.5 lines.
constexpr int kVirtualWidth = 640;
constexpr int kVirtualHeight = 522;

constexpr std::uint32_t kBlack = 0xFF000000u;

} // namespace

Video::Video() : picture_(static_cast<std::size_t>(kWidth) * kHeight, kBlack) { power_on(); }

void Video::set_characters(std::span<const std::uint8_t, kCharacterRomSize> rom) {
  std::ranges::copy(rom, rom_.begin());
}

void Video::power_on() {
  text_.fill(kBlank);
  graphics_.fill(0);
  palette_.fill(0);
  palette_pixels_.fill(kBlack);
  reset();
}

void Video::reset() {
  eighty_ = false;
  second_set_ = false;
  graphics_y_ = 0;
  graphics_x_ = 0;
  graphics_mode_ = 0;
  graphics_control_ = kMemoryClosed | kShowText | kShowGraphics;
  graphics_shown_ = false;
}

// ---- the registers and the memories ----

std::uint8_t Video::read_text(int row, int column) const {
  return row < kRows && column < kColumns ? text_[static_cast<std::size_t>(row * kColumns + column)] : std::uint8_t{0};
}

void Video::write_text(int now, int row, int column, std::uint8_t value) {
  if (row < kRows && column < kColumns) {
    run_until(now);
    text_[static_cast<std::size_t>(row * kColumns + column)] = value;
  }
}

void Video::set_text_mode(int now, bool eighty_columns, bool second_set) {
  run_until(now);
  eighty_ = eighty_columns;
  second_set_ = second_set;
}

std::size_t Video::graphics_place() const {
  if (graphics_y_ < kGraphicsLines) {
    return graphics_x_ < kColumns ? static_cast<std::size_t>(graphics_y_ * kColumns + graphics_x_) : kNowhere;
  }
  if (graphics_x_ < kDrawnFirstColumn || graphics_x_ >= kColumns) {
    return kNowhere;
  }
  return static_cast<std::size_t>(kDrawnCharacters + (graphics_y_ - kGraphicsLines) * 16 + graphics_x_ -
                                  kDrawnFirstColumn);
}

std::uint8_t Video::read_graphics(int now, int reg) const {
  if (reg == 2) {
    return static_cast<std::uint8_t>((line_blanking(now) ? 1 : 0) | (frame_blanking(now) ? 2 : 0) |
                                     (graphics_control_ & kMemoryClosed));
  }
  if (reg == 3) {
    const std::size_t place = graphics_place();
    return place == kNowhere ? std::uint8_t{0} : graphics_[place];
  }
  return 0; // the first is the option board's switches
}

void Video::write_graphics(int now, int reg, std::uint8_t value) {
  switch (reg) {
  case 0:
    graphics_y_ = value;
    break;
  case 1:
    graphics_x_ = value;
    break;
  case 2:
    run_until(now);
    if ((value & kSetColour) != 0) {
      const std::size_t entry = value & 0x0F;
      palette_[entry] = static_cast<std::uint8_t>(~graphics_y_);
      palette_pixels_[entry] = graphics_pixel(palette_[entry]);
    } else {
      graphics_mode_ = value;
      graphics_shown_ = (value >> kModeShift & 3) != kOff;
    }
    graphics_control_ = value;
    break;
  default:
    if (const std::size_t place = graphics_place(); place != kNowhere) {
      run_until(now);
      graphics_[place] = value;
    }
    break;
  }
}

// ---- the picture ----

std::uint32_t Video::grey(int level) const {
  const auto value = static_cast<std::uint32_t>(level);
  if (monitor_ == Monitor::kGreen) {
    return kBlack | value / 5 << 16 | value << 8 | value * 2 / 5;
  }
  return kBlack | value << 16 | value << 8 | value;
}

std::uint32_t Video::graphics_pixel(std::uint8_t value) const {
  if (monitor_ != Monitor::kColour) {
    return grey(value);
  }
  // one line for each colour goes to the monitor, of the byte's highest bits
  return kBlack | ((value & 0x40) != 0 ? 0xFF0000u : 0) | ((value & 0x80) != 0 ? 0x00FF00u : 0) |
         ((value & 0x10) != 0 ? 0x0000FFu : 0);
}

void Video::set_monitor(Monitor monitor) {
  monitor_ = monitor;
  std::ranges::transform(palette_, palette_pixels_.begin(),
                         [this](std::uint8_t value) { return graphics_pixel(value); });
}

void Video::run_until(int now) {
  const int target = std::min(now / kCellCycles, kCellsPerLine * kLines);
  if (!render_) {
    cell_ = std::max(cell_, target);
    return;
  }
  while (cell_ < target) {
    const int line = cell_ / kCellsPerLine;
    const int column = cell_ % kCellsPerLine;
    if (line >= kHeight) {
      cell_ = target;
      return;
    }
    if (column >= kColumns) {
      cell_ = std::min(target, (line + 1) * kCellsPerLine);
      continue;
    }
    draw_cell(line, column);
    ++cell_;
  }
}

void Video::draw_cell(int line, int column) {
  std::uint32_t* out = picture_.data() + static_cast<std::ptrdiff_t>(line) * kWidth + column * kCellDots;
  std::fill_n(out, kCellDots, kBlack);
  const bool colour = monitor_ == Monitor::kColour;
  const bool closed = (graphics_control_ & kMemoryClosed) != 0;
  if (graphics_shown_ && closed && line < kGraphicsLines && (colour || (graphics_control_ & kShowGraphics) != 0)) {
    draw_graphics(line, column, out);
  }
  if (!colour || (graphics_control_ & kShowText) != 0) {
    draw_text(line, column, out);
  }
}

void Video::draw_graphics(int line, int column, std::uint32_t* out) const {
  const int mode = graphics_mode_ >> kModeShift & 3;
  if (mode == kMedium) {
    const int page = (graphics_mode_ & kSecondPage) != 0 ? 1 : 0;
    const std::uint8_t dots = graphics_[static_cast<std::size_t>(((line & ~1) + page) * kColumns + column)];
    std::fill_n(out, kCellDots / 2, palette_pixels_[(dots & 3u) | (dots >> 2 & 0x0Cu)]);
    std::fill_n(out + kCellDots / 2, kCellDots / 2, palette_pixels_[(dots >> 2 & 3u) | (dots >> 4 & 0x0Cu)]);
    return;
  }
  std::uint8_t dots = graphics_[static_cast<std::size_t>(line * kColumns + column)];
  if (mode == kHigh) {
    for (int dot = 0; dot < kCellDots; dot += 2) {
      std::fill_n(out + dot, 2, palette_pixels_[dots & 3u]);
      dots = static_cast<std::uint8_t>(dots >> 2);
    }
    return;
  }
  const std::uint32_t white = grey(kWhiteLevel);
  for (int dot = 0; dot < kCellDots; ++dot) {
    if ((dots >> (7 - dot) & 1) != 0) {
      out[dot] = white;
    }
  }
}

// `column` is of 80; in 40 columns two cells share a character, each with half of its dots.
void Video::draw_text(int line, int column, std::uint32_t* out) const {
  const std::size_t code =
      text_[static_cast<std::size_t>(line / kRowLines * kColumns + (eighty_ ? column : column / 2))];
  const bool high = code > kBlank;
  const bool dim = high && (second_set_ || code < kFirstWhiteBlock) && monitor_ != Monitor::kColour;
  const std::uint8_t dots =
      rom_[(second_set_ ? kSetSize : 0) + code * 16 + static_cast<std::size_t>(line % kRowLines)];
  if (dots == 0) {
    return;
  }
  const std::uint32_t pixel = grey(dim ? kGreyLevel : kWhiteLevel);
  for (int dot = 0; dot < kCellDots; ++dot) {
    const int from = eighty_ ? dot : (column % 2 * kCellDots + dot) / 2;
    if ((dots >> (7 - from) & 1) != 0) {
      out[dot] = pixel;
    }
  }
}

void Video::end_frame() {
  run_until(kFrameCycles);
  cell_ = 0;
}

emu::VideoView Video::view() const {
  return {.pixels = picture_.data(),
          .width = kWidth,
          .height = kHeight,
          .pitch = kWidth,
          .virtual_width = kVirtualWidth,
          .virtual_height = kVirtualHeight};
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("rm480z_video", 1, [&] {
    archive.sync_array("text", std::span(text_));
    archive.sync_array("graphics", std::span(graphics_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("eighty", eighty_);
    archive.sync("second_set", second_set_);
    archive.sync("graphics_y", graphics_y_);
    archive.sync("graphics_x", graphics_x_);
    archive.sync("graphics_mode", graphics_mode_);
    archive.sync("graphics_control", graphics_control_);
    archive.sync("graphics_shown", graphics_shown_);
    archive.sync("cell", cell_);
  });
  if (archive.is_reading()) {
    set_monitor(monitor_);
  }
}

} // namespace vitrine::cores::rm480z
