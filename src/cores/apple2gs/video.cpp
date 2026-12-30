// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2video.cpp, apple2video.h, apple2gs.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/apple2gs/video.h"

#include <algorithm>

namespace vitrine::cores::apple2gs {

namespace {

constexpr std::uint32_t rgb12(unsigned value) {
  return 0xFF000000u | ((value >> 8) & 15) * 0x110000u | ((value >> 4) & 15) * 0x1100u | (value & 15) * 0x11u;
}

// The sixteen colours of low resolution, text and the border (Hardware Reference, table 4-3).
constexpr std::array<std::uint32_t, 16> kColours = {
    rgb12(0x000), rgb12(0xD03), rgb12(0x009), rgb12(0xD2D), rgb12(0x072), rgb12(0x555), rgb12(0x22F), rgb12(0x6AF),
    rgb12(0x850), rgb12(0xF60), rgb12(0xAAA), rgb12(0xF98), rgb12(0x1D0), rgb12(0xFF0), rgb12(0x4F9), rgb12(0xFFF)};

// The colour of a dot from the seven dots round it (bit 3 is the dot itself), for a dot at a multiple of four; the four
// bits turn with the dot's place. Runs of equal dots get one colour: MAME's table, which gives the solid colours and
// fringes of an RGB picture of these modes.
constexpr std::array<std::uint8_t, 128> kDotColours = {
    0x0, 0x0, 0x0, 0x0, 0x8, 0x0, 0x0, 0x0, 0x1, 0x1, 0x5, 0x1, 0x9, 0x9, 0xd, 0xf, 0x2, 0x2, 0x6, 0x6, 0xa, 0xa,
    0xe, 0xe, 0x3, 0x3, 0x3, 0x3, 0xb, 0xb, 0xf, 0xf, 0x0, 0x0, 0x4, 0x4, 0xc, 0xc, 0xc, 0xc, 0x5, 0x5, 0x5, 0x5,
    0x9, 0x9, 0xd, 0xf, 0x0, 0x2, 0x6, 0x6, 0xe, 0xa, 0xe, 0xe, 0x7, 0x7, 0x7, 0x7, 0xf, 0xf, 0xf, 0xf, 0x0, 0x0,
    0x0, 0x0, 0x8, 0x8, 0x8, 0x8, 0x1, 0x1, 0x5, 0x1, 0x9, 0x9, 0xd, 0xf, 0x0, 0x2, 0x6, 0x6, 0xa, 0xa, 0xa, 0xa,
    0x3, 0x3, 0x3, 0x3, 0xb, 0xb, 0xf, 0xf, 0x0, 0x0, 0x4, 0x4, 0xc, 0xc, 0xc, 0xc, 0x1, 0x1, 0x5, 0x5, 0x9, 0x9,
    0xd, 0xd, 0x0, 0x2, 0x6, 0x6, 0xe, 0xa, 0xe, 0xe, 0xf, 0xf, 0xf, 0x7, 0xf, 0xf, 0xf, 0xf};

constexpr unsigned turn_left(unsigned nibble, unsigned count) {
  count &= 3;
  return ((nibble << count) | (nibble >> (4 - count))) & 15;
}

// Seven dots, each twice.
constexpr unsigned double_dots(unsigned seven) {
  unsigned result = 0;
  for (unsigned bit = 0; bit < 7; ++bit) {
    if (((seven >> bit) & 1) != 0) {
      result |= 3u << (bit * 2);
    }
  }
  return result;
}

constexpr auto kDoubled = [] {
  std::array<std::uint16_t, 128> table{};
  for (unsigned i = 0; i < table.size(); ++i) {
    table[i] = static_cast<std::uint16_t>(double_dots(i));
  }
  return table;
}();

// A colour `weight` sevenths of the way from a to b.
constexpr std::uint32_t mix(std::uint32_t a, std::uint32_t b, unsigned weight) {
  std::uint32_t result = 0xFF000000u;
  for (unsigned shift = 0; shift < 24; shift += 8) {
    const unsigned from = (a >> shift) & 0xFF;
    const unsigned to = (b >> shift) & 0xFF;
    result |= ((from * (7 - weight) + to * weight + 3) / 7) << shift;
  }
  return result;
}

constexpr int kRowCells = kLineCycles;
// The row's first cell is the left border's, which the beam reaches in the last cycles of the line before.
constexpr int kCellOffset = Video::kSideCells - kFirstColumn;
// The VGC reads the next line's palette in the eight cycles after its control byte.
constexpr int kPaletteCell = 57 + kCellOffset;
constexpr int kPictureLines = 192, kSuperLines = 200;

} // namespace

void VideoSwitches::sync_state(emu::StateArchive& archive) {
  archive.sync("Text", text);
  archive.sync("Mixed", mixed);
  archive.sync("Page2", page2);
  archive.sync("Hires", hires);
  archive.sync("Store80", store80);
  archive.sync("Columns80", columns80);
  archive.sync("AlternateSet", alternate_set);
  archive.sync("DoubleRes", double_res);
  archive.sync("TextColours", text_colours);
  archive.sync("Border", border);
  archive.sync("NewVideo", new_video);
  archive.sync("Language", language);
}

Video::Video(std::span<const std::uint8_t> memory, std::span<const std::uint8_t> characters)
    : memory_(memory), characters_(characters),
      image_(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(kHeight), 0xFF000000u) {}

void Video::power_on() {
  switches = {};
  controls_.fill(0);
  palette_.fill(0xFF000000u);
  control_ = 0;
  fill_ = 0;
}

emu::VideoView Video::view(bool pal) const {
  // A cycle is 14 clocks of 14.318 MHz, of which 752 and 240 lines fill 644 x 480 (the Apple II core's measure); 50 Hz
  // puts a fifth more lines on the same screen.
  constexpr int kVirtualWidth = 623, kVirtualHeight = 480;
  return {image_.data(), kWidth, kHeight, kWidth, pal ? kVirtualWidth * 6 / 5 : kVirtualWidth, kVirtualHeight};
}

void Video::run_to(int line, int cycle) {
  const auto target = static_cast<std::uint32_t>(line * kRowCells + cycle + kCellOffset);
  while (position_ < target) {
    fetch(static_cast<int>(position_ / kRowCells), static_cast<int>(position_ % kRowCells));
    ++position_;
  }
}

void Video::end_frame(int lines) {
  run_to(lines, 0);
  position_ -= static_cast<std::uint32_t>(lines * kRowCells);
  ++frames_;
}

std::uint8_t Video::latch_control(int picture_line) {
  const auto line = static_cast<std::size_t>(picture_line);
  const std::uint8_t control = memory_[((line & 1) != 0 ? 0x19E80u : 0x15E80u) + (line >> 1)];
  controls_[line] = control;
  return control;
}

void Video::latch_palette() {
  const std::size_t base = (control_ & 0x0Fu) * 16u;
  for (std::size_t i = 0; i < 16; ++i) {
    const unsigned low = memory_[0x15F00 + base + i];
    const unsigned high = memory_[0x19F00 + base + i];
    palette_[i] = rgb12(((high & 15) << 8) | low);
  }
}

// ---- the scanner ----

void Video::fetch(int row, int cell) {
  if (cell == kPaletteCell) {
    const int next = row + 1 - kTopBorder;
    if (next >= 0 && next < kSuperLines && switches.super()) {
      control_ = controls_[static_cast<std::size_t>(next)];
      latch_palette();
    }
    return;
  }
  if (cell == kCells) {
    if (drawing_ && row < kHeight) {
      draw_row(row);
    }
    return;
  }
  if (cell > kCells) {
    return;
  }
  auto& c = cells_[static_cast<std::size_t>(cell)];
  const int line = row - kTopBorder;
  const int column = cell - kSideCells;
  if (line < 0 || line >= (switches.super() ? kSuperLines : kPictureLines) || column < 0 || column >= kColumns) {
    c.kind = Kind::Border;
    c.front = switches.border;
    return;
  }
  if (switches.super()) {
    const auto address = static_cast<std::size_t>(line * 80 + column * 2);
    c.kind = (control_ & 0x80) != 0 ? Kind::Super640 : Kind::Super320;
    // A cycle takes four bytes: two from each half of the interleaved screen.
    c.bits = static_cast<std::uint16_t>(memory_[0x12000 + address] << 8 | memory_[0x16000 + address]);
    c.front = memory_[0x12001 + address];
    c.back = memory_[0x16001 + address];
    return;
  }
  fetch_apple2(line, column, c);
}

std::uint8_t Video::glyph(std::uint8_t code, int row) const {
  std::size_t index = code;
  std::uint8_t invert = 0;
  if (!switches.alternate_set) {
    if (code >= 0x40 && code < 0x80) {
      index &= 0x3F;
      invert = (frames_ & 16) != 0 ? 0x7F : 0;
    }
  } else if (code >= 0x60 && code < 0x80) { // lower case in inverse
    index |= 0x80;
    invert = 0x7F;
  }
  if ((switches.language & 0x08) != 0) {
    index |= static_cast<std::size_t>(switches.language >> 5) << 8;
  }
  const std::size_t address = (index * 8 + static_cast<std::size_t>(row)) & (characters_.size() - 1);
  return static_cast<std::uint8_t>((characters_[address] & 0x7F) ^ invert);
}

void Video::fetch_apple2(int line, int column, Cell& cell) {
  const bool text = switches.text || (switches.mixed && line >= 160);
  const bool wide = switches.columns80 && (text || switches.double_res);
  const auto row = static_cast<std::size_t>((((line >> 3) & 7) << 7) + (line >> 6) * 40 + column);
  const bool second = switches.page2 && !switches.store80;
  if (text || !switches.hires) {
    const std::size_t address = row + (second ? 0x800 : 0x400);
    const std::uint8_t main = memory_[address];
    const std::uint8_t aux = memory_[0x10000 + address];
    if (text) {
      cell.kind = Kind::Dots;
      cell.front = switches.text_colours >> 4;
      cell.back = switches.text_colours & 0x0F;
      cell.bits = wide ? static_cast<std::uint16_t>(glyph(aux, line & 7) | (glyph(main, line & 7) << 7))
                       : kDoubled[glyph(main, line & 7)];
      return;
    }
    const int shift = line & 4;
    cell.kind = Kind::Blocks;
    cell.back = (main >> shift) & 0x0F;
    cell.front = wide ? static_cast<std::uint8_t>(turn_left((aux >> shift) & 0x0Fu, 1)) : cell.back;
    return;
  }
  const std::size_t address = row + (second ? 0x4000 : 0x2000) + static_cast<std::size_t>((line & 7) << 10);
  const std::uint8_t main = memory_[address];
  const bool monochrome = (switches.new_video & 0x20) != 0 && switches.double_res;
  if (wide) {
    cell.kind = monochrome ? Kind::Dots : Kind::Colour80;
    cell.bits = static_cast<std::uint16_t>((memory_[0x10000 + address] & 0x7F) | ((main & 0x7F) << 7));
  } else {
    cell.kind = monochrome ? Kind::Dots : Kind::Colour;
    unsigned bits = kDoubled[main & 0x7F];
    // Bit 7 delays the byte by half a dot, except in the 40-column mode with double resolution on.
    if ((main & 0x80) != 0 && !switches.double_res) {
      const Cell* before = column > 0 ? &cell - 1 : nullptr;
      const unsigned last = before != nullptr && before->kind == Kind::Colour ? before->bits >> 13 : 0u;
      bits = (bits * 2 + last) & 0x3FFF;
    }
    cell.bits = static_cast<std::uint16_t>(bits);
  }
  cell.front = 15;
  cell.back = 0;
}

std::uint32_t Video::scanner_address(int h, int v, int lines) const {
  if (switches.super()) {
    if (h >= 25) {
      return static_cast<std::uint32_t>(0x16000 - 50 + 1 + v * 80 + h * 2);
    }
    if (h >= 9 && h <= 16) {
      const int palette = v < kSuperLines ? controls_[static_cast<std::size_t>(v)] & 0x0F : 0;
      return static_cast<std::uint32_t>(0x19F00 - 18 + 1 + palette * 16 + h * 2);
    }
    return static_cast<std::uint32_t>(0x19E80 + (v >> 1));
  }
  // The Apple II's counters: H has two zero states, and V runs from 256 with a preset at the end.
  const int h_state = h - (h > 0 ? 1 : 0);
  const int v_state = 256 + v - (v >= 256 ? lines : 0);
  const int v3 = (v_state >> 6) & 1, v4 = (v_state >> 7) & 1;
  const bool hires = switches.hires && !switches.text && !(switches.mixed && v4 != 0 && ((v_state >> 5) & 1) != 0);
  const int sum = (0x0D + ((h_state >> 3) & 7) + (v4 << 3 | v3 << 2 | v4 << 1 | v3)) & 15;
  int address = (h_state & 7) | sum << 3 | ((v_state >> 3) & 7) << 7;
  const bool second = switches.page2 && !switches.store80;
  if (hires) {
    address |= (v_state & 7) << 10 | (second ? 0x4000 : 0x2000);
  } else {
    address |= second ? 0x800 : 0x400;
  }
  return static_cast<std::uint32_t>(address);
}

std::uint8_t Video::scanner_byte(int h, int v, int lines) const {
  return memory_[scanner_address(h, v, lines) & 0x1FFFF];
}

// ---- drawing ----

// Fourteen dots over 32 pixels: a pixel on a dot's edge takes its share of both.
void Video::draw_dots(const std::array<std::uint32_t, 14>& dots, std::uint32_t* out) const {
  for (unsigned pixel = 0; pixel < static_cast<unsigned>(kCellWidth); ++pixel) {
    const unsigned start = pixel * 7;
    const unsigned dot = start >> 4;
    const unsigned end = start + 7;
    const unsigned over = (end >> 4) != dot ? (end & 15) : 0;
    const std::uint32_t colour = dots[dot];
    out[pixel] = over == 0 || dots[dot + 1] == colour ? colour : mix(colour, dots[dot + 1], over);
  }
}

void Video::draw_super(const Cell& cell, std::uint32_t* out) {
  const std::array<std::uint8_t, 4> bytes = {static_cast<std::uint8_t>(cell.bits >> 8),
                                             static_cast<std::uint8_t>(cell.bits), cell.front, cell.back};
  if (cell.kind == Kind::Super640) {
    // Each of a byte's four pixels has its own quarter of the palette.
    constexpr std::array<std::size_t, 4> kQuarters = {8, 12, 0, 4};
    for (const auto byte : bytes) {
      for (unsigned pixel = 0; pixel < 4; ++pixel) {
        const std::uint32_t colour = palette_[kQuarters[pixel] + ((byte >> (6 - pixel * 2)) & 3u)];
        *out++ = colour;
        *out++ = colour;
      }
    }
    return;
  }
  const bool filling = (control_ & 0x20) != 0;
  for (const auto byte : bytes) {
    for (const int shift : {4, 0}) {
      auto pixel = static_cast<std::uint8_t>((byte >> shift) & 0x0F);
      if (filling && pixel == 0) {
        pixel = fill_;
      }
      fill_ = pixel;
      std::fill_n(out, 4, palette_[pixel]);
      out += 4;
    }
  }
}

void Video::draw_row(int row) {
  std::uint32_t* out = &image_[static_cast<std::size_t>(row) * static_cast<std::size_t>(kWidth)];
  // Fill mode starts with the palette's own number, or with 2 for palette 0 (John Brooks's measurements, from MAME).
  const std::uint8_t seed = control_ & 0x1F;
  fill_ = seed == 0 ? 2 : (seed & 0x0F);
  for (std::size_t i = 0; i < cells_.size(); ++i, out += kCellWidth) {
    const Cell& cell = cells_[i];
    if (cell.kind == Kind::Border) {
      std::fill_n(out, kCellWidth, kColours[cell.front & 0x0F]);
      continue;
    }
    if (cell.kind == Kind::Super320 || cell.kind == Kind::Super640) {
      draw_super(cell, out);
      continue;
    }
    std::array<std::uint32_t, 14> dots;
    if (cell.kind == Kind::Blocks) {
      std::fill_n(dots.begin(), 7, kColours[cell.front]);
      std::fill_n(dots.begin() + 7, 7, kColours[cell.back]);
    } else if (cell.kind == Kind::Dots) {
      for (unsigned dot = 0; dot < 14; ++dot) {
        dots[dot] = kColours[((cell.bits >> dot) & 1) != 0 ? cell.front : cell.back];
      }
    } else {
      const auto neighbour = [&](const Cell& other) { return other.kind == cell.kind ? other.bits : std::uint16_t{0}; };
      const unsigned window = (neighbour(cells_[i - 1]) >> 11) | (static_cast<unsigned>(cell.bits) << 3) |
                              (static_cast<unsigned>(neighbour(cells_[i + 1])) << 17);
      const auto first = static_cast<unsigned>(i - kSideCells) * 14 + (cell.kind == Kind::Colour80 ? 1 : 0);
      for (unsigned dot = 0; dot < 14; ++dot) {
        dots[dot] = kColours[turn_left(kDotColours[(window >> dot) & 0x7F], first + dot)];
      }
    }
    draw_dots(dots, out);
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("Video", 1, [&] {
    switches.sync_state(archive);
    archive.sync_array("Controls", std::span(controls_));
    archive.sync_array("Palette", std::span(palette_));
    archive.sync("Control", control_);
    archive.sync("Position", position_);
    archive.sync("Frames", frames_);
  });
}

} // namespace vitrine::cores::apple2gs
