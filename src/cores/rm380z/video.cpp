// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/rm380z/video.h"

#include <algorithm>

namespace vitrine::cores::rm380z {
namespace {

// Port &FBFC.
constexpr std::uint8_t kOpenMemory = 0x04;
constexpr std::uint8_t kCharacterMemory = 0x08;
constexpr std::uint8_t kSmoothScroll = 0x10; // the program gives the characters' line
constexpr std::uint8_t kEightyColumns = 0x20;
constexpr std::uint8_t kAttributeMemory = 0x40;
// Port &FBFD.
constexpr std::uint8_t kScrollMask = 0x1F;
constexpr std::uint8_t kHideText = 0x80;
// The attributes.
constexpr std::uint8_t kUnderline = 0x02;
constexpr std::uint8_t kDim = 0x04;
constexpr std::uint8_t kReverse = 0x08;
constexpr int kUnderlineFrom = 8; // these two lines of a character are replaced by the two after its ten

// Port &FB00.
constexpr std::uint8_t kLowNibble = 0x01; // falling: into the palette
constexpr std::uint8_t kHighNibble = 0x02;
constexpr std::uint8_t kGraphicsMemory = 0x04;
constexpr std::uint8_t kModeHigh = 0x03;
constexpr std::uint8_t kModeMedium0 = 0xA3;
constexpr std::uint8_t kModeMedium1 = 0xC3;

constexpr int kGraphicsLines = 192;
constexpr int kGraphicsRowBytes = 1280; // 16 lines of 320 dots
constexpr int kBlank = 0x80;

constexpr int kWhiteLevel = 255;
constexpr int kGreyLevel = 160;

// The picture's shape on a 4:3 monitor: 40 of the line's 52 us and 240 of the field's 287.5 lines.
constexpr int kVirtualWidth = 640;
constexpr int kVirtualHeight = 522;

constexpr std::uint32_t kBlack = 0xFF000000u;

} // namespace

Video::Video(Board board) : board_(board), picture_(static_cast<std::size_t>(kWidth) * kHeight, kBlack) { power_on(); }

void Video::set_characters(std::span<const std::uint8_t, kCharacterRomSize> rom) {
  std::ranges::copy(rom, rom_.begin());
}
void Video::set_small_characters(std::span<const std::uint8_t, kSmallCharacterSize> rom) {
  std::ranges::copy(rom, small_rom_.begin());
}

void Video::power_on() {
  characters_.fill(kBlank);
  attributes_.fill(0);
  drawn_characters_.fill(0);
  graphics_.fill(0);
  reset();
}

void Video::reset() {
  control_ = 0;
  counter_ = 0;
  row_ = 0;
  dot_line_ = 0;
  character_ = 0;
  graphics_control_ = 0;
  graphics_page_ = 0;
  graphics_mode_ = GraphicsMode::kOff;
  for (std::size_t entry = 0; entry < kGraphicsColours; ++entry) {
    set_graphics_colour(entry, 0);
  }
}

// ---- the registers ----

bool Video::eighty() const { return board_ == Board::kVdu80 && (control_ & kEightyColumns) != 0; }

void Video::set_control(int now, std::uint8_t value) {
  run_until(now);
  control_ = value;
}

void Video::write_counter(int now, std::uint8_t value) {
  if (board_ == Board::kVdu40) {
    return;
  }
  run_until(now);
  if ((control_ & kCharacterMemory) == 0) {
    counter_ = value;
  } else if (character_ >= 128) {
    drawn_characters_[(character_ & 127u) * 16 + (dot_line_ & 0x0Fu)] = value;
  }
}

std::uint8_t Video::read_counter() const {
  if (board_ == Board::kVdu40 || (control_ & kCharacterMemory) == 0) {
    return 0;
  }
  const std::size_t place = (character_ & 127u) * 16 + (dot_line_ & 0x0Fu);
  return character_ >= 128 ? drawn_characters_[place] : rom_[place];
}

void Video::write_row(int now, std::uint8_t value) {
  run_until(now);
  if ((control_ & kOpenMemory) == 0) {
    dot_line_ = value;
  } else if ((control_ & kCharacterMemory) != 0) {
    character_ = value;
  }
  row_ = value;
}

void Video::write_graphics_control(int now, std::uint8_t value) {
  run_until(now);
  const auto fell = static_cast<std::uint8_t>(graphics_control_ & ~value);
  const std::size_t entry = graphics_page_ >> 4;
  if ((fell & kLowNibble) != 0) {
    set_graphics_colour(entry, static_cast<std::uint8_t>((palette_[entry] & 0xF0) | (graphics_page_ & 0x0F)));
  } else if ((fell & kHighNibble) != 0) {
    set_graphics_colour(entry, static_cast<std::uint8_t>((palette_[entry] & 0x0F) | graphics_page_ << 4));
  }
  if (value == kModeHigh) {
    graphics_mode_ = GraphicsMode::kHigh;
  } else if (value == kModeMedium0) {
    graphics_mode_ = GraphicsMode::kMedium0;
  } else if (value == kModeMedium1) {
    graphics_mode_ = GraphicsMode::kMedium1;
  }
  graphics_control_ = value;
}

void Video::set_graphics_colour(std::size_t entry, std::uint8_t value) {
  palette_[entry] = value;
  palette_pixels_[entry] = graphics_pixel(value);
}

// ---- the memory ----

std::size_t Video::text_place(std::uint16_t address) const {
  const int offset = address & 0x7FF;
  const int column = eighty() ? offset & 0x7F : offset & 0x3F;
  const int row = eighty() ? offset >> 7 | (row_ & 0x0F) << 1 : offset >> 6;
  const int columns = eighty() ? kColumns : kColumns / 2;
  if (offset >= 0x600 || column >= columns || (eighty() && offset >= 0x100) || row >= kRows) {
    return kNowhere;
  }
  return static_cast<std::size_t>((row + (counter_ & kScrollMask)) % kRows * kColumns + column);
}

std::size_t Video::graphics_place(std::uint16_t address) const {
  const std::size_t page = graphics_page_ & 0x0F;
  const std::size_t offset = address & 0x7FF;
  if (page < 12) {
    return page * kGraphicsRowBytes + offset % kGraphicsRowBytes;
  }
  return std::size_t{12} * kGraphicsRowBytes + (page & 3) * 256 + (offset & 0xFF); // characters for the graphics
}

std::uint8_t Video::read(std::uint16_t address) const {
  if ((graphics_control_ & kGraphicsMemory) != 0) {
    return graphics_[graphics_place(address)];
  }
  const std::size_t place = text_place(address);
  if (place == kNowhere) {
    return 0;
  }
  return board_ == Board::kVdu80 && (control_ & kAttributeMemory) != 0 ? attributes_[place] : characters_[place];
}

void Video::write(int now, std::uint16_t address, std::uint8_t value) {
  run_until(now);
  if ((graphics_control_ & kGraphicsMemory) != 0) {
    graphics_[graphics_place(address)] = value;
    return;
  }
  const std::size_t place = text_place(address);
  if (place == kNowhere) {
    return;
  }
  if (board_ == Board::kVdu80 && (control_ & kAttributeMemory) != 0) {
    attributes_[place] = value;
  } else {
    characters_[place] = value;
    attributes_[place] = 0; // a character comes without any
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
  // GRGBRGBR, the highest bit of each first
  const auto bit = [&](int number) { return static_cast<std::uint32_t>(value >> number & 1); };
  const std::uint32_t red = (bit(6) << 2 | bit(3) << 1 | bit(0)) * 255 / 7;
  const std::uint32_t green = (bit(7) << 2 | bit(5) << 1 | bit(2)) * 255 / 7;
  const std::uint32_t blue = (bit(4) << 1 | bit(1)) * 255 / 3;
  return kBlack | red << 16 | green << 8 | blue;
}

void Video::set_monitor(Monitor monitor) {
  monitor_ = monitor;
  std::ranges::transform(palette_, palette_pixels_.begin(), [this](std::uint8_t value) { return graphics_pixel(value); });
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

// `column` is of 80; in 40 columns two cells share a character, each with half of its dots.
Video::Cell Video::cell_at(int line, int column) const {
  const int row = (line / kRowLines + (counter_ & kScrollMask)) % kRows;
  const std::size_t place = static_cast<std::size_t>(row * kColumns + (eighty() ? column : column / 2));
  const std::uint8_t code = characters_[place];
  Cell cell{0, grey(kWhiteLevel)};

  if (board_ == Board::kVdu40) {
    const int dot_line = line % kRowLines;
    if (code < 128) {
      // the chip's five dots, with one to the left of them and two to the right; its stand-in's letters are wider
      cell.dots = small_rom_[code * 10u + static_cast<std::size_t>(dot_line)];
    } else {
      // blocks of 4x4, 4x3 and 4x3 dots
      const int block = dot_line < 4 ? 0 : dot_line < 7 ? 2 : 4;
      cell.dots = static_cast<std::uint8_t>(((code >> block & 1) != 0 ? 0xF0 : 0) | ((code >> block & 2) != 0 ? 0x0F : 0));
      cell.colour = grey(code >= 0xC0 ? kWhiteLevel : kGreyLevel);
    }
    return cell;
  }

  const std::uint8_t attributes = attributes_[place];
  int dot_line = (control_ & kSmoothScroll) != 0 ? dot_line_ & 0x0F : line % kRowLines;
  if ((attributes & kUnderline) != 0 && dot_line >= kUnderlineFrom && dot_line < kRowLines) {
    dot_line += 2;
  }
  const std::size_t at = (code & 127u) * 16 + static_cast<std::size_t>(dot_line);
  cell.dots = code >= 128 ? drawn_characters_[at] : rom_[at];
  if ((attributes & kReverse) != 0) {
    cell.dots = static_cast<std::uint8_t>(~cell.dots);
  }
  if ((attributes & kDim) != 0) {
    cell.colour = grey(kGreyLevel);
  }
  return cell;
}

void Video::draw_graphics(int line, int column, std::uint32_t* out) const {
  if (graphics_mode_ == GraphicsMode::kOff || line >= kGraphicsLines) {
    return;
  }
  // rows of 80 columns, and a column's 16 lines one after the other
  const std::size_t at =
      static_cast<std::size_t>(line / 16 * kGraphicsRowBytes + column * 16) + static_cast<std::size_t>(line % 16);
  if (graphics_mode_ == GraphicsMode::kHigh) {
    std::uint8_t dots = graphics_[at];
    for (int dot = 0; dot < kCellDots; dot += 2) {
      std::fill_n(out + dot, 2, palette_pixels_[dots & 3u]);
      dots = static_cast<std::uint8_t>(dots >> 2);
    }
    return;
  }
  const std::size_t page = graphics_mode_ == GraphicsMode::kMedium1 ? 1 : 0;
  const std::uint8_t dots = graphics_[(at & ~std::size_t{1}) | page];
  std::fill_n(out, kCellDots / 2, palette_pixels_[(dots & 3u) | (dots >> 2 & 0x0Cu)]);
  std::fill_n(out + kCellDots / 2, kCellDots / 2, palette_pixels_[(dots >> 2 & 3u) | (dots >> 4 & 0x0Cu)]);
}

void Video::draw_cell(int line, int column) {
  std::uint32_t* out = picture_.data() + static_cast<std::ptrdiff_t>(line) * kWidth + column * kCellDots;
  std::fill_n(out, kCellDots, kBlack);
  draw_graphics(line, column, out);
  if ((control_ & kOpenMemory) != 0 || (counter_ & kHideText) != 0) {
    return;
  }
  const Cell cell = cell_at(line, column);
  if (cell.dots == 0) {
    return;
  }
  for (int dot = 0; dot < kCellDots; ++dot) {
    const int from = eighty() ? dot : (column % 2 * kCellDots + dot) / 2;
    if ((cell.dots >> (7 - from) & 1) != 0) {
      out[dot] = cell.colour;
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
  archive.section("rm380z_video", 1, [&] {
    archive.sync_array("characters", std::span(characters_));
    archive.sync_array("attributes", std::span(attributes_));
    archive.sync_array("drawn_characters", std::span(drawn_characters_));
    archive.sync_array("graphics", std::span(graphics_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync("control", control_);
    archive.sync("counter", counter_);
    archive.sync("row", row_);
    archive.sync("dot_line", dot_line_);
    archive.sync("character", character_);
    archive.sync("graphics_control", graphics_control_);
    archive.sync("graphics_page", graphics_page_);
    archive.sync("graphics_mode", graphics_mode_);
    archive.sync("cell", cell_);
  });
  if (archive.is_reading()) {
    set_monitor(monitor_);
  }
}

} // namespace vitrine::cores::rm380z
