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
  foreground_ = kDefaultColour;
  background_ = kDefaultColour;
  reset_scroll_region();
  saved_row_ = saved_column_ = 0;
  expect_ = Expect::kText;
  new_row_ = 0;
  bell_ = false;
  params_.fill(-1);
  param_count_ = 0;
  private_ = false;
  in_param_ = false;
  osc_escape_ = false;
  wrap_ = false;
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
  case Expect::kCsi:
    if (character >= '0' && character <= '9') {
      if (param_count_ < static_cast<int>(params_.size())) {
        int& value = params_[static_cast<std::size_t>(param_count_)];
        value = std::min((value < 0 ? 0 : value * 10) + (character - '0'), 9999);
        in_param_ = true;
      }
      break;
    }
    if (character == ';') {
      if (param_count_ < static_cast<int>(params_.size())) {
        ++param_count_;
      }
      in_param_ = false;
      break;
    }
    if (character == '?' && param_count_ == 0 && !in_param_) {
      private_ = true;
      break;
    }
    if (character >= 0x40 && character <= 0x7E) {
      if (in_param_ && param_count_ < static_cast<int>(params_.size())) {
        ++param_count_;
      }
      in_param_ = false;
      expect_ = Expect::kText;
      csi(character);
    }
    break;
  case Expect::kOsc:
    if (character == 0x07) {
      expect_ = Expect::kText;
    } else if (osc_escape_ && character == '\\') {
      expect_ = Expect::kText;
    }
    osc_escape_ = character == kEscape;
    break;
  }
}

void AsciiTerminal::control(std::uint8_t code) {
  if (type_ == Type::kAnsi) {
    wrap_ = wrap_ && (code == kBell || code == kEscape);
    switch (code) {
    case kBell:
      bell_ = true;
      return;
    case kBackspace:
      column_ = std::max(column_ - 1, 0);
      return;
    case kTab:
      column_ = std::min((column_ / kTabWidth + 1) * kTabWidth, kColumns - 1);
      return;
    case kLineFeed:
    case 0x0B: // vertical tab
    case 0x0C:
      line_feed_ansi();
      return; // form feed
    case kReturn:
      column_ = 0;
      return;
    case kEscape:
      expect_ = Expect::kCommand;
      return;
    default:
      return; // the other C0 codes do nothing
    }
  }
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
  if (type_ == Type::kAnsi) {
    command_ansi(code);
  } else if (type_ == Type::kVt52) {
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
  if (wrap_) { // the last character went to the last column: the line ends now that another comes, as a VT100's does
    wrap_ = false;
    column_ = 0;
    line_feed_ansi();
  }
  cells_[place(row_, column_)] = {character, attributes_, foreground_, background_};
  if (column_ + 1 < kColumns) {
    ++column_;
  } else if (type_ == Type::kAnsi) {
    wrap_ = true;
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

// The ANSI terminal's line feed: within the scroll region, which may leave rows below it alone.
void AsciiTerminal::line_feed_ansi() {
  if (row_ == scroll_bottom_) {
    scroll_region(scroll_top_, scroll_bottom_, 1);
  } else if (row_ + 1 < kRows) {
    ++row_;
  }
}

void AsciiTerminal::reverse_line_feed_ansi() {
  if (row_ == scroll_top_) {
    scroll_region(scroll_top_, scroll_bottom_, -1);
  } else if (row_ > 0) {
    --row_;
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

void AsciiTerminal::command_ansi(std::uint8_t code) {
  wrap_ = wrap_ && code == '[';
  switch (code) {
  case '[':
    params_.fill(-1);
    param_count_ = 0;
    private_ = false;
    in_param_ = false;
    expect_ = Expect::kCsi;
    break;
  case ']':
    expect_ = Expect::kOsc;
    osc_escape_ = false;
    break;
  case '7':
    saved_row_ = row_;
    saved_column_ = column_;
    break;
  case '8':
    row_ = std::clamp(saved_row_, 0, kRows - 1);
    column_ = std::clamp(saved_column_, 0, kColumns - 1);
    break;
  case 'D':
    line_feed_ansi();
    break;
  case 'M':
    reverse_line_feed_ansi();
    break;
  case 'E':
    column_ = 0;
    line_feed_ansi();
    break;
  case 'c':
    reset();
    break; // RIS: everything back to power-on
  case '(':
  case ')':
  case '*':
  case '+':
    expect_ = Expect::kIgnored;
    break; // character set designation: one more character
  case '=':
  case '>':
    break; // keypad modes
  default:
    break;
  }
}

int AsciiTerminal::param(std::size_t index, int fallback) const {
  if (index >= static_cast<std::size_t>(param_count_)) {
    return fallback;
  }
  const int value = params_[index];
  return value < 0 ? fallback : value;
}

void AsciiTerminal::csi(std::uint8_t code) {
  const auto number = [&](std::size_t index, int fallback) { return param(index, fallback); };
  wrap_ = wrap_ && code == 'm';
  switch (code) {
  case 'A':
    row_ = std::max(row_ - std::max(number(0, 1), 1), 0);
    break;
  case 'B':
    row_ = std::min(row_ + std::max(number(0, 1), 1), kRows - 1);
    break;
  case 'C':
    column_ = std::min(column_ + std::max(number(0, 1), 1), kColumns - 1);
    break;
  case 'D':
    column_ = std::max(column_ - std::max(number(0, 1), 1), 0);
    break;
  case 'E':
    row_ = std::min(row_ + std::max(number(0, 1), 1), kRows - 1);
    column_ = 0;
    break;
  case 'F':
    row_ = std::max(row_ - std::max(number(0, 1), 1), 0);
    column_ = 0;
    break;
  case 'G':
  case '`':
    column_ = std::clamp(number(0, 1) - 1, 0, kColumns - 1);
    break;
  case 'd':
    row_ = std::clamp(number(0, 1) - 1, 0, kRows - 1);
    break;
  case 'H':
  case 'f':
    row_ = std::clamp(number(0, 1) - 1, 0, kRows - 1);
    column_ = std::clamp(number(1, 1) - 1, 0, kColumns - 1);
    break;
  case 'J':
    erase_display(number(0, 0));
    break;
  case 'K':
    erase_line(number(0, 0));
    break;
  case 'L':
    insert_lines(std::max(number(0, 1), 1));
    break;
  case 'M':
    delete_lines(std::max(number(0, 1), 1));
    break;
  case '@': {
    const int count = std::min(std::max(number(0, 1), 1), kColumns - column_);
    const auto from = cells_.begin() + static_cast<std::ptrdiff_t>(place(row_, column_));
    const auto end = cells_.begin() + static_cast<std::ptrdiff_t>(place(row_ + 1, 0));
    std::move_backward(from, end - count, end);
    std::fill(from, from + count, Cell{});
    break;
  }
  case 'P': {
    const int count = std::min(std::max(number(0, 1), 1), kColumns - column_);
    const auto from = cells_.begin() + static_cast<std::ptrdiff_t>(place(row_, column_));
    const auto end = cells_.begin() + static_cast<std::ptrdiff_t>(place(row_ + 1, 0));
    std::move(from + count, end, from);
    std::fill(end - count, end, Cell{});
    break;
  }
  case 'X': {
    const int count = std::min(std::max(number(0, 1), 1), kColumns - column_);
    clear(place(row_, column_), place(row_, column_) + static_cast<std::size_t>(count));
    break;
  }
  case 'S':
    scroll_region(scroll_top_, scroll_bottom_, std::max(number(0, 1), 1));
    break;
  case 'T':
    scroll_region(scroll_top_, scroll_bottom_, -std::max(number(0, 1), 1));
    break;
  case 'r': {
    const int top = std::clamp(number(0, 1) - 1, 0, kRows - 1);
    const int bottom = std::clamp(number(1, kRows) - 1, 0, kRows - 1);
    if (top < bottom) {
      scroll_top_ = top;
      scroll_bottom_ = bottom;
      home();
    }
    break;
  }
  case 'm':
    sgr();
    break;
  case 'n': {
    const int what = number(0, 0);
    if (what == 6) { // DSR: where is the cursor? 1-based, as the answer goes
      send(kEscape);
      send('[');
      const auto digits = [this](int value) {
        char text[8] = {};
        int length = 0;
        do {
          text[length++] = static_cast<char>('0' + value % 10);
          value /= 10;
        } while (value > 0 && length < static_cast<int>(sizeof(text)));
        while (length > 0) {
          send(static_cast<std::uint8_t>(text[--length]));
        }
      };
      digits(row_ + 1);
      send(';');
      digits(column_ + 1);
      send('R');
    } else if (what == 5) { // status: all is well
      send(kEscape);
      send('[');
      send('0');
      send('n');
    }
    break;
  }
  case 'c': { // DA: a VT100 with advanced video
    if (number(0, 0) == 0) {
      for (const std::uint8_t c : {kEscape, std::uint8_t{'['}, std::uint8_t{'?'}, std::uint8_t{'1'}, std::uint8_t{';'},
                                   std::uint8_t{'2'}, std::uint8_t{'c'}}) {
        send(c);
      }
    }
    break;
  }
  case 's':
    saved_row_ = row_;
    saved_column_ = column_;
    break;
  case 'u':
    row_ = std::clamp(saved_row_, 0, kRows - 1);
    column_ = std::clamp(saved_column_, 0, kColumns - 1);
    break;
  default:
    break; // h, l (modes), t and the rest change nothing here
  }
}

void AsciiTerminal::sgr() {
  if (param_count_ == 0) {
    attributes_ = 0;
    foreground_ = background_ = kDefaultColour;
    return;
  }
  for (int index = 0; index < param_count_; ++index) {
    const int value = param(index, 0);
    switch (value) {
    case 0:
      attributes_ = 0;
      foreground_ = background_ = kDefaultColour;
      break;
    case 1:
      attributes_ |= kBold;
      break;
    case 2:
      attributes_ |= kDim;
      break;
    case 7:
      attributes_ |= kReverse;
      break;
    case 22:
      attributes_ &= static_cast<std::uint8_t>(~(kBold | kDim));
      break;
    case 27:
      attributes_ &= static_cast<std::uint8_t>(~kReverse);
      break;
    case 39:
      foreground_ = kDefaultColour;
      break;
    case 49:
      background_ = kDefaultColour;
      break;
    default:
      if (value >= 30 && value <= 37) {
        foreground_ = static_cast<std::uint8_t>(value - 30);
      } else if (value >= 40 && value <= 47) {
        background_ = static_cast<std::uint8_t>(value - 40);
      } else if (value >= 90 && value <= 97) {
        foreground_ = static_cast<std::uint8_t>(value - 90);
        attributes_ |= kBold;
      } else if (value >= 100 && value <= 107) {
        background_ = static_cast<std::uint8_t>(value - 100);
      }
      break;
    }
  }
}

void AsciiTerminal::erase_display(int how) {
  if (how == 0) {
    clear(place(row_, column_), cells_.size());
  } else if (how == 1) {
    clear(0, place(row_, column_) + 1);
  } else {
    clear(0, cells_.size());
  }
}

void AsciiTerminal::erase_line(int how) {
  if (how == 0) {
    clear(place(row_, column_), place(row_ + 1, 0));
  } else if (how == 1) {
    clear(place(row_, 0), place(row_, column_) + 1);
  } else {
    clear(place(row_, 0), place(row_ + 1, 0));
  }
}

void AsciiTerminal::scroll_region(int top, int bottom, int count) {
  const int rows = bottom - top + 1;
  if (rows <= 0 || count == 0) {
    return;
  }
  if (count >= rows) {
    clear(place(top, 0), place(bottom + 1, 0));
    return;
  }
  if (count > 0) { // the lines move up
    std::move(cells_.begin() + static_cast<std::ptrdiff_t>(place(top + count, 0)),
              cells_.begin() + static_cast<std::ptrdiff_t>(place(bottom + 1, 0)),
              cells_.begin() + static_cast<std::ptrdiff_t>(place(top, 0)));
    clear(place(bottom - count + 1, 0), place(bottom + 1, 0));
  } else {
    const int down = -count;
    std::move_backward(cells_.begin() + static_cast<std::ptrdiff_t>(place(top, 0)),
                       cells_.begin() + static_cast<std::ptrdiff_t>(place(bottom - down + 1, 0)),
                       cells_.begin() + static_cast<std::ptrdiff_t>(place(bottom + 1, 0)));
    clear(place(top, 0), place(top + down, 0));
  }
}

void AsciiTerminal::insert_lines(int count) {
  if (row_ < scroll_top_ || row_ > scroll_bottom_) {
    return;
  }
  count = std::min(count, scroll_bottom_ - row_ + 1);
  std::move_backward(cells_.begin() + static_cast<std::ptrdiff_t>(place(row_, 0)),
                     cells_.begin() + static_cast<std::ptrdiff_t>(place(scroll_bottom_ - count + 1, 0)),
                     cells_.begin() + static_cast<std::ptrdiff_t>(place(scroll_bottom_ + 1, 0)));
  clear(place(row_, 0), place(row_ + count, 0));
}

void AsciiTerminal::delete_lines(int count) {
  if (row_ < scroll_top_ || row_ > scroll_bottom_) {
    return;
  }
  count = std::min(count, scroll_bottom_ - row_ + 1);
  std::move(cells_.begin() + static_cast<std::ptrdiff_t>(place(row_ + count, 0)),
            cells_.begin() + static_cast<std::ptrdiff_t>(place(scroll_bottom_ + 1, 0)),
            cells_.begin() + static_cast<std::ptrdiff_t>(place(row_, 0)));
  clear(place(scroll_bottom_ - count + 1, 0), place(scroll_bottom_ + 1, 0));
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

void AsciiTerminal::draw(std::uint32_t* pixels, std::ptrdiff_t stride, const Inks& inks, bool cursor_shown,
                         const Colours* ansi) const {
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
      std::uint32_t front = ink;
      std::uint32_t back = inks[0];
      if (ansi != nullptr) {
        if (shown.foreground < 8) {
          front = (*ansi)[shown.foreground] | ((shown.attributes & kBold) != 0 ? 0x00555555u : 0u);
        }
        if (shown.background < 8) {
          back = (*ansi)[shown.background];
        }
      }
      for (int dot = 0; dot < kCellWidth; ++dot) {
        *out++ = (dots << dot & 0x80) != 0 ? front : back;
      }
    }
  }
}

void AsciiTerminal::sync_state(emu::StateArchive& archive) {
  archive.section("ascii_terminal", 2, [&] {
    const bool old = archive.is_reading() && archive.section_version() == 1;
    if (old) {
      std::array<std::uint8_t, static_cast<std::size_t>(kRows) * kColumns * 2> cells{};
      archive.sync_array("cells", std::span(cells));
      for (std::size_t i = 0; i < cells_.size(); ++i) {
        cells_[i] = {static_cast<std::uint8_t>(cells[i * 2] & 0x7F), cells[i * 2 + 1]};
      }
    } else {
      std::array<std::uint8_t, static_cast<std::size_t>(kRows) * kColumns * 4> cells{};
      for (std::size_t i = 0; i < cells_.size(); ++i) {
        cells[i * 4] = cells_[i].character;
        cells[i * 4 + 1] = cells_[i].attributes;
        cells[i * 4 + 2] = cells_[i].foreground;
        cells[i * 4 + 3] = cells_[i].background;
      }
      archive.sync_array("cells", std::span(cells));
      if (archive.is_reading()) {
        for (std::size_t i = 0; i < cells_.size(); ++i) {
          cells_[i] = {static_cast<std::uint8_t>(cells[i * 4] & 0x7F), cells[i * 4 + 1], cells[i * 4 + 2],
                       cells[i * 4 + 3]};
        }
      }
    }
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
    if (!old) {
      archive.sync("foreground", foreground_);
      archive.sync("background", background_);
      archive.sync("scroll_top", scroll_top_);
      archive.sync("scroll_bottom", scroll_bottom_);
      archive.sync("saved_row", saved_row_);
      archive.sync("saved_column", saved_column_);
      archive.sync_array("params", std::span(params_));
      archive.sync("param_count", param_count_);
      archive.sync("private", private_);
      archive.sync("in_param", in_param_);
      archive.sync("osc_escape", osc_escape_);
      archive.sync("wrap", wrap_);
    }
    if (archive.is_reading()) {
      expect_ = static_cast<Expect>(std::min<std::uint8_t>(expect, static_cast<std::uint8_t>(Expect::kOsc)));
      // from a file, which may be damaged
      row_ = std::clamp(row_, 0, kRows - 1);
      column_ = std::clamp(column_, 0, kColumns - 1);
      first_ %= kQueueSize;
      queued_ = std::min<std::uint32_t>(queued_, kQueueSize);
      foreground_ %= kDefaultColour + 1;
      background_ %= kDefaultColour + 1;
      scroll_top_ = std::clamp(scroll_top_, 0, kRows - 2);
      scroll_bottom_ = std::clamp(scroll_bottom_, scroll_top_ + 1, kRows - 1);
      saved_row_ = std::clamp(saved_row_, 0, kRows - 1);
      saved_column_ = std::clamp(saved_column_, 0, kColumns - 1);
      param_count_ = std::clamp(param_count_, 0, static_cast<int>(params_.size()));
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
