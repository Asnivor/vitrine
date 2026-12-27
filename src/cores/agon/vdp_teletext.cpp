// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Lennart Benschop (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/agon_ttxt.h

#include "cores/agon/vdp_teletext.h"

#include "cores/agon/vdp_teletext_font.h"

#include <algorithm>

namespace vitrine::agon {

namespace {

using Glyph = std::array<std::uint8_t, Teletext::kHeight * 2>;
constexpr int kGlyphs = 256;

struct Glyphs {
  std::array<std::array<Glyph, kGlyphs>, 3> parts{}; // whole, and the two halves of double height

  Glyphs() {
    auto& whole = parts[0];
    for (std::size_t c = 0; c < kTeletextLetters.size(); ++c) {
      for (std::size_t row = 0; row < Teletext::kHeight; ++row) {
        whole[c + 32][row * 2] = static_cast<std::uint8_t>(kTeletextLetters[c][row] >> 8);
        whole[c + 32][row * 2 + 1] = static_cast<std::uint8_t>(kTeletextLetters[c][row]);
      }
    }
    for (std::size_t pattern = 0; pattern < 64; ++pattern) {
      const std::size_t place = 128 + (pattern & 31) + (pattern >= 32 ? 64 : 0);
      whole[place] = blocks(pattern, true);
      whole[place + 32] = blocks(pattern, false);
    }
    for (std::size_t c = 32; c < kGlyphs; ++c) {
      for (std::size_t row = 0; row < Teletext::kHeight; ++row) {
        for (std::size_t byte = 0; byte < 2; ++byte) {
          parts[1][c][row * 2 + byte] = whole[c][row / 2 * 2 + byte];
          parts[2][c][row * 2 + byte] = whole[c][(9 + (row + 1) / 2) * 2 + byte];
        }
      }
    }
  }

  // Two by three blocks of 6, 7 and 6 rows; separated ones have an edge of a dot.
  static Glyph blocks(std::size_t pattern, bool contiguous) {
    Glyph glyph{};
    std::size_t row = 0;
    for (const std::size_t height : {6U, 7U, 6U}) {
      for (std::size_t i = 0; i < height; ++i, ++row) {
        const bool edge = i == 0 || i == height - 1;
        const std::uint8_t dots = contiguous ? 0xFF : edge ? 0x00 : 0x7E;
        glyph[row * 2] = (pattern & 1) != 0 ? dots : 0;
        glyph[row * 2 + 1] = (pattern & 2) != 0 ? dots : 0;
      }
      pattern >>= 2;
    }
    return glyph;
  }
};

const Glyphs& glyphs() {
  static const Glyphs built;
  return built;
}

constexpr std::array<Colour, 8> kColours{0x00, 0x30, 0x0C, 0x3C, 0x03, 0x33, 0x0F, 0x3F};

constexpr bool is_control(std::uint8_t c) { return (c & 0x60) == 0; }

} // namespace

void Teletext::start() {
  canvas_->fill_glyphs = true;
  window_ = {0, 0, kColumns - 1, kRows - 1};
  clear();
}

std::uint8_t Teletext::character(int x, int y) const {
  const int column = x / kWidth;
  const int row = y / kHeight;
  return x < 0 || y < 0 || column >= kColumns || row >= kRows
             ? 0
             : page_[static_cast<std::size_t>(row * kColumns + column)];
}

std::uint8_t Teletext::glyph_of(std::uint8_t character) const {
  std::uint8_t c = character == '#' ? '_' : character == '_' ? '`' : character == '`' ? '#' : character;
  c &= 0x7F;
  if (has(Graphics) && (c & 0x20) != 0) {
    c = static_cast<std::uint8_t>(c + (has(Separate) ? 128 : 96));
  }
  return c;
}

void Teletext::show(int column, int row, std::uint8_t glyph) {
  if (has(Conceal) || (has(LowerHalf) && !has(Tall)) || (has(Flash) && !flash_on_)) {
    glyph = ' ';
  }
  canvas_->pen = ink_;
  canvas_->brush = paper_;
  canvas_->draw_glyph(column * kWidth, row * kHeight, kWidth, kHeight,
                      glyphs().parts[static_cast<std::size_t>(part_)][glyph]);
}

// Goes along a row for what its control codes say, up to a column or, when it draws, to the end. A code for double
// height changes the row below as well.
void Teletext::process(int row, int column, Task task) {
  bool redraw = task == Task::Repaint;
  std::uint8_t before = 0;
  do {
    const auto line = static_cast<std::size_t>(row);
    const int end = task == Task::Scan ? column : kColumns;
    part_ = Part::Whole;
    flags_ = tall_[line] == 2 ? LowerHalf : 0;
    before = tall_[line];
    if (task == Task::Update && tall_[line] == 1) {
      tall_[line] = 0;
      if (row < kRows - 1) {
        tall_[line + 1] = 0;
      }
    }
    paper_ = kColours[0];
    ink_ = kColours[7];
    std::uint8_t held = 0;
    for (int i = 0; i < end; ++i) {
      const std::uint8_t c = at(i, row);
      if (task == Task::Update && i == column) {
        redraw = true;
      }
      if (!is_control(c)) {
        const std::uint8_t glyph = glyph_of(c);
        held = glyph >= 128 ? glyph : std::uint8_t{0};
        if (redraw) {
          show(i, row, glyph);
        }
        continue;
      }
      const std::uint8_t code = c & 0x1F;
      switch (code) { // these count from their own place on
      case 0x09:
        set(Flash, false);
        redraw = redraw && task != Task::Flash;
        break;
      case 0x0C:
        set(Tall, false);
        held = 0;
        part_ = Part::Whole;
        break;
      case 0x0D:
        set(Tall, true);
        held = 0;
        if (tall_[line] == 0) {
          tall_[line] = 1;
          if (row < kRows - 1) {
            tall_[line + 1] = 2;
          }
        }
        part_ = tall_[line] == 1 ? Part::Upper : Part::Lower;
        break;
      case 0x18:
        set(Conceal, true);
        break;
      case 0x1C:
        paper_ = kColours[0];
        break;
      case 0x1D:
        paper_ = ink_;
        break;
      case 0x1E:
        set(Hold, true);
        break;
      default:
        break;
      }
      if (redraw) {
        show(i, row, held != 0 && has(Hold) ? held : std::uint8_t{' '});
      }
      switch (code) { // and these from the next
      case 0x08:
        set(Flash, true);
        redraw = redraw || task == Task::Flash;
        break;
      case 0x19:
        set(Separate, false);
        break;
      case 0x1A:
        set(Separate, true);
        break;
      case 0x1F:
        set(Hold, false);
        break;
      default:
        if (const int colour = code & 7; colour != 0 && (code & 8) == 0) {
          const bool graphics = (code & 0x10) != 0;
          ink_ = kColours[static_cast<std::size_t>(colour)];
          held = graphics ? held : std::uint8_t{0};
          set(Graphics, graphics);
          set(Conceal, false);
        }
        break;
      }
    }
    ++row;
    column = 0;
  } while (row < kRows && before != tall_[static_cast<std::size_t>(row - 1)]);
}

void Teletext::draw(int x, int y, std::uint8_t character) {
  const int column = x / kWidth;
  const int row = y / kHeight;
  if (x < 0 || y < 0 || column >= kColumns || row >= kRows) {
    return;
  }
  const std::uint8_t old = at(column, row);
  at(column, row) = character;
  if (is_control(character) || is_control(old) || (column < kColumns - 1 && is_control(at(column + 1, row)))) {
    process(row, column, Task::Update);
    last_row_ = -1;
    return;
  }
  if (column != last_column_ + 1 || row != last_row_) {
    process(row, column, Task::Scan);
    last_column_ = column;
    last_row_ = row;
  }
  show(column, row, glyph_of(character));
}

void Teletext::repaint() {
  tall_ = {};
  for (int row = 0; row < kRows; ++row) {
    process(row, kColumns, Task::Repaint);
  }
}

void Teletext::scroll(int dx, int dy) {
  if (whole_window() && dy < 0) {
    std::copy(page_.begin() + kColumns, page_.end(), page_.begin());
    std::fill(page_.end() - kColumns, page_.end(), std::uint8_t{' '});
    --last_row_;
    std::copy(tall_.begin() + 1, tall_.end(), tall_.begin());
    tall_[kRows - 1] = tall_[kRows - 2] == 1 ? 2 : 0;
    canvas_->scroll({0, 0, canvas_->width() - 1, canvas_->height() - 1}, 0, -kHeight);
    if (tall_[0] == 2) {
      tall_[0] = 1;
      process(0, 0, Task::Update);
      last_row_ = -1;
    }
    return;
  }
  const auto old = page_;
  const int right = dy == 0 ? (dx < 0 ? -1 : 1) : 0;
  const int down = dy < 0 ? -1 : dy > 0 ? 1 : 0;
  for (int row = window_.y1; row <= window_.y2; ++row) {
    for (int column = window_.x1; column <= window_.x2; ++column) {
      const int from_column = column - right;
      const int from_row = row - down;
      at(column, row) = window_.contains(from_column, from_row)
                            ? old[static_cast<std::size_t>(from_row * kColumns + from_column)]
                            : std::uint8_t{' '};
    }
  }
  repaint();
}

void Teletext::clear() {
  last_row_ = -1;
  last_column_ = -1;
  if (whole_window()) {
    page_.fill(' ');
    tall_ = {};
    canvas_->clear();
    return;
  }
  for (int row = window_.y1; row <= window_.y2; ++row) {
    for (int column = window_.x1; column <= window_.x2; ++column) {
      at(column, row) = ' ';
    }
  }
  repaint();
}

void Teletext::flash() {
  flash_on_ = !flash_on_;
  const Colour paper = paper_;
  const Colour ink = ink_;
  bool any = false;
  for (int row = 0; row < kRows; ++row) {
    const auto start = page_.begin() + row * kColumns;
    if (std::any_of(start, start + kColumns, [](std::uint8_t c) { return (c & 0x7F) == 0x08; })) {
      process(row, kColumns, Task::Flash);
      any = true;
    }
  }
  if (any) {
    if (last_row_ >= 0) {
      process(last_row_, last_column_, Task::Scan);
    }
    canvas_->brush = paper;
    canvas_->pen = ink;
  }
}

void Teletext::sync_state(emu::StateArchive& ar) {
  ar.sync_array("page", std::span(page_));
  ar.sync_array("tall", std::span(tall_));
  ar.sync("window_x1", window_.x1);
  ar.sync("window_y1", window_.y1);
  ar.sync("window_x2", window_.x2);
  ar.sync("window_y2", window_.y2);
  ar.sync("last_row", last_row_);
  ar.sync("last_column", last_column_);
  ar.sync("flags", flags_);
  ar.sync("part", part_);
  ar.sync("ink", ink_);
  ar.sync("paper", paper_);
  ar.sync("flash_on", flash_on_);
}

} // namespace vitrine::agon
