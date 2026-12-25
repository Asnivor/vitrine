// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pk8000/picture.h"

#include <algorithm>

namespace vitrine::cores::pk8000 {
namespace {

constexpr int kTopLine = 23;     // the first line on the screen
constexpr int kPictureLine = 71; // and of the picture
constexpr int kPictureLines = 192;
constexpr int kLeftDot = 60;          // the first dot on the screen
constexpr int kPictureDot = 64;       // and of the picture
constexpr int kNarrowPictureDot = 78; // in mode 0
constexpr int kFetchDot = 80;         // before this the page and the characters' place are taken for the line
constexpr int kFrameDots = Picture::kLineDots * Picture::kLines;

constexpr int kBlack = 0;
constexpr int kWhite = 15;

constexpr int kNarrowCell = 6;
constexpr int kWideCell = 8;
constexpr int kNarrowColumns = 40;
constexpr int kNarrowRowBytes = 64;
constexpr int kColumns = 32;
constexpr int kThirdLines = 64;
constexpr int kThirdRowBytes = 0x100;
constexpr int kThirdPatternBytes = 0x800;

constexpr int kPageSize = 0x4000;

std::array<std::uint32_t, 16> make_palette(bool monochrome) {
  // Bit 0 is brightness, bit 1 green, bit 2 blue and bit 3 red.
  constexpr std::uint32_t kDim = 0xA8;
  constexpr std::uint32_t kBright = 0xFF;
  std::array<std::uint32_t, 16> palette{};
  for (std::uint32_t colour = 0; colour < palette.size(); ++colour) {
    const std::uint32_t level = (colour & 1) != 0 ? kBright : kDim;
    const std::uint32_t red = (colour & 8) != 0 ? level : 0;
    const std::uint32_t green = (colour & 2) != 0 ? level : 0;
    const std::uint32_t blue = (colour & 4) != 0 ? level : 0;
    const std::uint32_t grey = (299 * red + 587 * green + 114 * blue) / 1000;
    palette[colour] = 0xFF000000u | (monochrome ? grey * 0x010101u : (red << 16) | (green << 8) | blue);
  }
  return palette;
}

} // namespace

Picture::Picture(std::span<const std::uint8_t, 0x10000> ram) : ram_(ram), palette_(make_palette(false)) {
  pixels_.fill(palette_[kBlack]);
}

void Picture::set_monochrome(bool on) { palette_ = make_palette(on); }

void Picture::reset() {
  mode_ = 1;
  page_ = next_page_ = 0;
  glyphs_ = next_glyphs_ = 0;
  text_ = patterns_ = colours_ = 0;
  pair_ = 0;
  enabled_ = false;
  groups_.fill(0);
}

// The dot of the frame at which a port's write shows, for an instruction that began at `state`.
int Picture::shows_at(int state) const {
  constexpr int kDelay = 33;
  constexpr int kDelayWide = 25;
  return state * kDotsPerState + (wide_borders() ? kDelayWide : kDelay);
}

void Picture::write_mode(std::uint8_t value, int state) {
  constexpr int kGraphics = 0x10;
  constexpr int kWide = 0x20;
  const int dot = shows_at(state);
  draw_to(dot);
  if ((value & kGraphics) != 0) {
    mode_ = (value & kWide) != 0 ? 3 : 2;
  } else {
    mode_ = (value & kWide) != 0 ? 0 : 1;
  }
  next_page_ = value >> 6;
  if (dot % kLineDots < kFetchDot) {
    page_ = next_page_;
  }
}

void Picture::write_enable(bool on, int state) {
  draw_to(shows_at(state));
  enabled_ = on;
}

void Picture::write_colours(std::uint8_t value, int state) {
  draw_to(shows_at(state));
  pair_ = value;
}

void Picture::write_text_base(std::uint8_t value, int state) {
  draw_to(shows_at(state));
  text_ = (value & 0x0F) << 10;
}

void Picture::write_glyph_base(std::uint8_t value, int state) {
  const int dot = shows_at(state);
  draw_to(dot);
  next_glyphs_ = (value & 0x0E) << 10;
  if (dot % kLineDots < kFetchDot) {
    glyphs_ = next_glyphs_;
  }
}

void Picture::write_pattern_base(std::uint8_t value, int state) {
  draw_to(shows_at(state));
  patterns_ = (~value & 0x08) << 10;
}

void Picture::write_colour_base(std::uint8_t value, int state) {
  draw_to(shows_at(state));
  colours_ = (~value & 0x08) << 10;
}

// The picture's own accesses keep the CPU out of these registers: a write is lost unless the picture is off.
void Picture::write_group_colours(int group, std::uint8_t value, int state) {
  if (mode_ == 1 && !enabled_) {
    draw_to(shows_at(state));
    groups_[static_cast<std::size_t>(group)] = value;
  }
}

void Picture::draw_to(int dot) {
  const int end = std::min(dot, kFrameDots);
  while (drawn_ < end) {
    const int line = drawn_ / kLineDots;
    const int from = drawn_ % kLineDots;
    const int to = std::min(kLineDots, from + end - drawn_);
    if (from == 0) {
      page_ = next_page_;
      glyphs_ = next_glyphs_;
    }
    draw(line, from, to);
    drawn_ += to - from;
  }
}

// Dots `from` to `to` of a line.
void Picture::draw(int line, int from, int to) {
  if (line < kTopLine || line >= kTopLine + kHeight || to <= kLeftDot) {
    return;
  }
  std::uint32_t* row = pixels_.data() + static_cast<std::ptrdiff_t>(line - kTopLine) * kWidth;
  const int start = mode_ == 0 ? kNarrowPictureDot : kPictureDot;
  int dot = std::max(from, kLeftDot);
  // Left of the picture there is no border.
  for (; dot < std::min(to, start); ++dot) {
    row[dot - kLeftDot] = palette_[kBlack];
  }
  if (dot >= to) {
    return;
  }
  const int picture_line = line - kPictureLine;
  if (picture_line < 0 || picture_line >= kPictureLines || mode_ == 3) {
    std::fill(row + (dot - kLeftDot), row + (to - kLeftDot), palette_[pair_ >> 4]);
  } else if (mode_ == 1 && !enabled_) {
    std::fill(row + (dot - kLeftDot), row + (to - kLeftDot), palette_[kWhite]);
  } else {
    draw_cells(picture_line, dot - start, to - start, row + (start - kLeftDot));
  }
}

std::uint8_t Picture::read(int address) const {
  return ram_[static_cast<std::size_t>((page_ & 3) * kPageSize + (address & (kPageSize - 1)))];
}

// Dots `from` to `to` of the picture's own line; `out` is its first.
void Picture::draw_cells(int line, int from, int to, std::uint32_t* out) const {
  const int width = mode_ == 0 ? kNarrowCell : kWideCell;
  const int row = line / 8;
  const int glyph_line = line % 8;
  int dot = from;
  while (dot < to) {
    // The last character of mode 0 shows all of its eight dots.
    const int column = std::min(dot / width, mode_ == 0 ? kNarrowColumns - 1 : kColumns - 1);
    const int first = column * width;
    const int end = column == kNarrowColumns - 1 ? to : std::min(to, first + width);
    int bits = 0;
    int pair = pair_;
    if (mode_ == 0) {
      const int code = read((text_ & ~0x0400) + row * kNarrowRowBytes + column);
      bits = read(glyphs_ + code * 8 + glyph_line);
    } else if (mode_ == 1) {
      const int code = read(text_ + row * kColumns + column);
      bits = read(glyphs_ + code * 8 + glyph_line);
      pair = groups_[static_cast<std::size_t>(code >> 3)];
    } else {
      const int third = line / kThirdLines;
      const int code = read(glyphs_ + third * kThirdRowBytes + (row % 8) * kColumns + column);
      const int offset = third * kThirdPatternBytes + code * 8 + glyph_line;
      bits = read(patterns_ + offset);
      pair = read(colours_ + offset);
    }
    const std::uint32_t ink = palette_[static_cast<std::size_t>(pair & 0x0F)];
    const std::uint32_t paper = palette_[static_cast<std::size_t>(pair >> 4)];
    for (; dot < end; ++dot) {
      out[dot] = ((bits << (dot - first)) & 0x80) != 0 ? ink : paper;
    }
  }
}

void Picture::sync_state(emu::StateArchive& archive) {
  archive.section("picture", 1, [&] {
    archive.sync("mode", mode_);
    archive.sync("page", page_);
    archive.sync("next_page", next_page_);
    archive.sync("glyphs", glyphs_);
    archive.sync("next_glyphs", next_glyphs_);
    archive.sync("text", text_);
    archive.sync("patterns", patterns_);
    archive.sync("colours", colours_);
    archive.sync("pair", pair_);
    archive.sync("enabled", enabled_);
    archive.sync_array("groups", std::span(groups_));
  });
}

} // namespace vitrine::cores::pk8000
