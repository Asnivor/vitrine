// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/terminal/ascii_terminal/ascii_terminal.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kBell = 0x07;
constexpr std::uint8_t kBackspace = 0x08;
constexpr std::uint8_t kTab = 0x09;
constexpr std::uint8_t kLineFeed = 0x0A;
constexpr std::uint8_t kUp = 0x0B;
constexpr std::uint8_t kRight = 0x0C;
constexpr std::uint8_t kReturn = 0x0D;
constexpr std::uint8_t kClear = 0x1A;
constexpr std::uint8_t kEscape = 0x1B;
constexpr std::uint8_t kHome = 0x1E;
constexpr std::uint8_t kNewLine = 0x1F;
constexpr int kTabWidth = 8;

// The characters from the space on, drawn by us: seven rows of five dots, the leftmost in bit 4.
constexpr int kGlyphRows = 7;
constexpr int kGlyphWidth = 5;
constexpr std::array<std::array<std::uint8_t, kGlyphRows>, 96> kFont = {{
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // space
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}, // !
    {0x0A, 0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00}, // "
    {0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A}, // #
    {0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04}, // $
    {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}, // %
    {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D}, // &
    {0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00}, // '
    {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}, // (
    {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}, // )
    {0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00}, // *
    {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}, // +
    {0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08}, // ,
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}, // -
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}, // .
    {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00}, // /
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, // 0
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 1
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, // 2
    {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}, // 3
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, // 4
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}, // 5
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, // 6
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, // 7
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, // 8
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}, // 9
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}, // :
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x04, 0x08}, // ;
    {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}, // <
    {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}, // =
    {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}, // >
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}, // ?
    {0x0E, 0x11, 0x01, 0x0D, 0x15, 0x15, 0x0E}, // @
    {0x04, 0x0A, 0x11, 0x11, 0x1F, 0x11, 0x11}, // A
    {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}, // B
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}, // C
    {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}, // D
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, // E
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}, // F
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, // G
    {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // H
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // I
    {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}, // J
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, // K
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}, // L
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, // M
    {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11}, // N
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // O
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}, // P
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, // Q
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}, // R
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, // S
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, // T
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // U
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}, // V
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}, // W
    {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}, // X
    {0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04}, // Y
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}, // Z
    {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}, // [
    {0x00, 0x10, 0x08, 0x04, 0x02, 0x01, 0x00}, // backslash
    {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}, // ]
    {0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00}, // ^
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}, // _
    {0x08, 0x04, 0x02, 0x00, 0x00, 0x00, 0x00}, // `
    {0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F}, // a
    {0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x1E}, // b
    {0x00, 0x00, 0x0E, 0x10, 0x10, 0x11, 0x0E}, // c
    {0x01, 0x01, 0x0D, 0x13, 0x11, 0x11, 0x0F}, // d
    {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E}, // e
    {0x06, 0x09, 0x08, 0x1C, 0x08, 0x08, 0x08}, // f
    {0x0F, 0x11, 0x11, 0x11, 0x0F, 0x01, 0x0E}, // g
    {0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x11}, // h
    {0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E}, // i
    {0x02, 0x00, 0x06, 0x02, 0x02, 0x12, 0x0C}, // j
    {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12}, // k
    {0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // l
    {0x00, 0x00, 0x1A, 0x15, 0x15, 0x11, 0x11}, // m
    {0x00, 0x00, 0x16, 0x19, 0x11, 0x11, 0x11}, // n
    {0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E}, // o
    {0x1E, 0x11, 0x11, 0x11, 0x1E, 0x10, 0x10}, // p
    {0x0F, 0x11, 0x11, 0x11, 0x0F, 0x01, 0x01}, // q
    {0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10}, // r
    {0x00, 0x00, 0x0E, 0x10, 0x0E, 0x01, 0x1E}, // s
    {0x08, 0x08, 0x1C, 0x08, 0x08, 0x09, 0x06}, // t
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D}, // u
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04}, // v
    {0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A}, // w
    {0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11}, // x
    {0x11, 0x11, 0x11, 0x11, 0x0F, 0x01, 0x0E}, // y
    {0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F}, // z
    {0x02, 0x04, 0x04, 0x08, 0x04, 0x04, 0x02}, // {
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, // |
    {0x08, 0x04, 0x04, 0x02, 0x04, 0x04, 0x08}, // }
    {0x00, 0x00, 0x08, 0x15, 0x02, 0x00, 0x00}, // ~
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // delete
}};
constexpr int kLeftMargin = 1;
constexpr int kDescent = 2; // how far g, p, q and y hang below the line

constexpr bool hangs(std::uint8_t character) {
  return character == 'g' || character == 'p' || character == 'q' || character == 'y';
}

// The dots of one row of a cell, the leftmost in bit 7.
std::uint8_t cell_dots(std::uint8_t character, int row) {
  const int glyph_row = hangs(character) ? row - kDescent : row;
  if (character < ' ' || glyph_row < 0 || glyph_row >= kGlyphRows) {
    return 0;
  }
  const auto dots = kFont[static_cast<std::size_t>(character - ' ')][static_cast<std::size_t>(glyph_row)];
  return static_cast<std::uint8_t>(dots << (AsciiTerminal::kCellWidth - kGlyphWidth - kLeftMargin));
}

} // namespace

void AsciiTerminal::reset() {
  cells_.fill({});
  home();
  attributes_ = 0;
  expect_ = Expect::kText;
  new_row_ = 0;
  bell_ = false;
  first_ = queued_ = 0;
}

void AsciiTerminal::receive(std::uint8_t character) {
  character &= 0x7F;
  switch (expect_) {
  case Expect::kText:
    if (character < ' ') {
      control(character);
    } else if (character != 0x7F) {
      put(character);
    }
    break;
  case Expect::kCommand:
    expect_ = Expect::kText;
    command(character);
    break;
  case Expect::kRow:
    new_row_ = character - ' ';
    expect_ = Expect::kColumn;
    break;
  case Expect::kColumn: {
    // a place that isn't on the screen changes nothing
    const int column = character - ' ';
    if (new_row_ >= 0 && new_row_ < kRows) {
      row_ = new_row_;
    }
    if (column >= 0 && column < kColumns) {
      column_ = column;
    }
    expect_ = Expect::kText;
    break;
  }
  case Expect::kIgnored: expect_ = Expect::kText; break;
  }
}

void AsciiTerminal::control(std::uint8_t code) {
  switch (code) {
  case kBell: bell_ = true; return;
  case kBackspace: column_ = std::max(column_ - 1, 0); return;
  case kLineFeed: line_feed(); return;
  case kReturn: column_ = 0; return;
  case kEscape: expect_ = Expect::kCommand; return;
  case kTab:
    if (type_ != Type::kAdm3a) { // which has none
      column_ = std::min((column_ / kTabWidth + 1) * kTabWidth, kColumns - 1);
    }
    return;
  default: break;
  }
  if (type_ == Type::kVt52) {
    return;
  }
  switch (code) {
  case kUp: row_ = std::max(row_ - 1, 0); break;
  case kRight: column_ = std::min(column_ + 1, kColumns - 1); break;
  case kClear: clear_all(); break;
  case kHome: home(); break;
  case kNewLine:
    if (type_ == Type::kTelevideo) {
      column_ = 0;
      line_feed();
    }
    break;
  default: break;
  }
}

void AsciiTerminal::command(std::uint8_t code) {
  if (type_ == Type::kVt52) {
    command_vt52(code);
  } else if (code == '=') {
    expect_ = Expect::kRow;
  } else if (type_ == Type::kTelevideo) {
    command_televideo(code);
  }
}

void AsciiTerminal::command_televideo(std::uint8_t code) {
  switch (code) {
  case '*':
  case '+':
  case ':':
  case ';': clear_all(); break;
  case 'T':
  case 't': clear_to_line_end(); break;
  case 'Y':
  case 'y': clear_to_screen_end(); break;
  case 'E': insert_line(row_); break;
  case 'R': delete_line(row_); break;
  case 'Q': insert_character(); break;
  case 'W': delete_character(); break;
  case ')': attributes_ |= kDim; break;
  case '(': attributes_ &= static_cast<std::uint8_t>(~kDim); break;
  case 'j': attributes_ |= kReverse; break;
  case 'k': attributes_ &= static_cast<std::uint8_t>(~kReverse); break;
  case 'G': // an attribute, and '.' the cursor's shape: one more character each
  case '.': expect_ = Expect::kIgnored; break;
  default: break;
  }
}

void AsciiTerminal::command_vt52(std::uint8_t code) {
  switch (code) {
  case 'A': row_ = std::max(row_ - 1, 0); break;
  case 'B': row_ = std::min(row_ + 1, kRows - 1); break;
  case 'C': column_ = std::min(column_ + 1, kColumns - 1); break;
  case 'D': column_ = std::max(column_ - 1, 0); break;
  case 'E': clear_all(); break;
  case 'H': home(); break;
  case 'I': reverse_line_feed(); break;
  case 'J': clear_to_screen_end(); break;
  case 'K': clear_to_line_end(); break;
  case 'L': insert_line(row_); break;
  case 'M': delete_line(row_); break;
  case 'N': delete_character(); break;
  case 'Y': expect_ = Expect::kRow; break;
  case 'Z': // which terminal is this? A VT52 without a printer
    for (const std::uint8_t c : {kEscape, std::uint8_t{'/'}, std::uint8_t{'K'}}) {
      send(c);
    }
    break;
  case 'p': attributes_ |= kReverse; break;
  case 'q': attributes_ &= static_cast<std::uint8_t>(~kReverse); break;
  default: break;
  }
}

void AsciiTerminal::put(std::uint8_t character) {
  cells_[place(row_, column_)] = {character, attributes_};
  if (column_ + 1 < kColumns) {
    ++column_;
  } else if (type_ != Type::kVt52) { // whose cursor stays at the end
    column_ = 0;
    line_feed();
  }
}

void AsciiTerminal::line_feed() {
  if (row_ + 1 < kRows) {
    ++row_;
  } else {
    delete_line(0);
  }
}

void AsciiTerminal::reverse_line_feed() {
  if (row_ > 0) {
    --row_;
  } else {
    insert_line(0);
  }
}

void AsciiTerminal::clear(std::size_t from, std::size_t to) {
  std::fill(cells_.begin() + static_cast<std::ptrdiff_t>(from), cells_.begin() + static_cast<std::ptrdiff_t>(to),
            Cell{});
}

void AsciiTerminal::clear_all() {
  clear(0, cells_.size());
  home();
}

void AsciiTerminal::insert_line(int row) {
  std::move_backward(cells_.begin() + static_cast<std::ptrdiff_t>(place(row, 0)), cells_.end() - kColumns,
                     cells_.end());
  clear(place(row, 0), place(row + 1, 0));
}

void AsciiTerminal::delete_line(int row) {
  const auto from = cells_.begin() + static_cast<std::ptrdiff_t>(place(row, 0));
  std::move(from + kColumns, cells_.end(), from);
  clear(place(kRows - 1, 0), cells_.size());
}

void AsciiTerminal::insert_character() {
  const auto from = cells_.begin() + static_cast<std::ptrdiff_t>(place(row_, column_));
  const auto end = cells_.begin() + static_cast<std::ptrdiff_t>(place(row_ + 1, 0));
  std::move_backward(from, end - 1, end);
  *from = Cell{};
}

void AsciiTerminal::delete_character() {
  const auto from = cells_.begin() + static_cast<std::ptrdiff_t>(place(row_, column_));
  const auto end = cells_.begin() + static_cast<std::ptrdiff_t>(place(row_ + 1, 0));
  std::move(from + 1, end, from);
  *(end - 1) = Cell{};
}

void AsciiTerminal::send(std::uint8_t character) {
  if (queued_ < kQueueSize) {
    queue_[(first_ + queued_) % kQueueSize] = character;
    ++queued_;
  }
}

void AsciiTerminal::send_arrow(Arrow arrow) {
  if (type_ == Type::kVt52) {
    send(kEscape);
    send(static_cast<std::uint8_t>('A' + static_cast<int>(arrow)));
    return;
  }
  switch (arrow) {
  case Arrow::kUp: send(kUp); break;
  case Arrow::kDown: send(kLineFeed); break;
  case Arrow::kRight: send(kRight); break;
  case Arrow::kLeft: send(kBackspace); break;
  }
}

std::optional<std::uint8_t> AsciiTerminal::take() {
  if (queued_ == 0) {
    return std::nullopt;
  }
  const auto character = queue_[first_];
  first_ = (first_ + 1) % kQueueSize;
  --queued_;
  return character;
}

bool AsciiTerminal::take_bell() {
  const bool rang = bell_;
  bell_ = false;
  return rang;
}

void AsciiTerminal::draw(std::uint32_t* pixels, std::ptrdiff_t stride, const Inks& inks, bool cursor_shown) const {
  for (int y = 0; y < kHeight; ++y) {
    std::uint32_t* out = pixels + y * stride;
    const int row = y / kCellHeight;
    for (int column = 0; column < kColumns; ++column) {
      const auto& shown = cell(row, column);
      auto dots = cell_dots(shown.character, y % kCellHeight);
      const bool cursor = cursor_shown && row == row_ && column == column_;
      if (cursor != ((shown.attributes & kReverse) != 0)) {
        dots = static_cast<std::uint8_t>(~dots);
      }
      const auto ink = inks[(shown.attributes & kDim) != 0 ? 1 : 2];
      for (int dot = 0; dot < kCellWidth; ++dot) {
        *out++ = (dots << dot & 0x80) != 0 ? ink : inks[0];
      }
    }
  }
}

void AsciiTerminal::sync_state(emu::StateArchive& archive) {
  archive.section("ascii_terminal", 1, [&] {
    std::array<std::uint8_t, static_cast<std::size_t>(kRows) * kColumns * 2> cells{};
    for (std::size_t i = 0; i < cells_.size(); ++i) {
      cells[i * 2] = cells_[i].character;
      cells[i * 2 + 1] = cells_[i].attributes;
    }
    archive.sync_array("cells", std::span(cells));
    auto expect = static_cast<std::uint8_t>(expect_);
    archive.sync("row", row_);
    archive.sync("column", column_);
    archive.sync("attributes", attributes_);
    archive.sync("expect", expect);
    archive.sync("new_row", new_row_);
    archive.sync("bell", bell_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("first", first_);
    archive.sync("queued", queued_);
    if (archive.is_reading()) {
      for (std::size_t i = 0; i < cells_.size(); ++i) {
        cells_[i] = {static_cast<std::uint8_t>(cells[i * 2] & 0x7F), cells[i * 2 + 1]};
      }
      expect_ = static_cast<Expect>(std::min<std::uint8_t>(expect, static_cast<std::uint8_t>(Expect::kIgnored)));
      // from a file, which may be damaged
      row_ = std::clamp(row_, 0, kRows - 1);
      column_ = std::clamp(column_, 0, kColumns - 1);
      first_ %= kQueueSize;
      queued_ = std::min<std::uint32_t>(queued_, kQueueSize);
    }
  });
}

void TerminalBell::run_to(std::int64_t now, std::int64_t frame_start, StereoSynth& out) {
  const auto latest = std::max<std::int64_t>(now - frame_start, 0);
  const auto at = [&](std::int64_t time) {
    return static_cast<std::uint32_t>(std::clamp<std::int64_t>(time - frame_start, 0, latest));
  };
  while (next_edge_ < ends_at_ && next_edge_ <= now) {
    speaker_.set_level(out, at(next_edge_), !speaker_.level());
    next_edge_ += half_wave_;
  }
  if (speaker_.level() && now >= ends_at_) {
    speaker_.set_level(out, at(ends_at_), false);
  }
}

void TerminalBell::sync_state(emu::StateArchive& archive) {
  archive.section("terminal_bell", 1, [&] {
    archive.sync("next_edge", next_edge_);
    archive.sync("ends_at", ends_at_);
    speaker_.sync_state(archive);
  });
}

} // namespace vitrine::devices
