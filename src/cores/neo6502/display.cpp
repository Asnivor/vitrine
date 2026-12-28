// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/{console,graphics,logo,cursor}.cpp

#include "cores/neo6502/display.h"

#include "cores/neo6502/data_tables.h"

#include <algorithm>
#include <bit>

namespace vitrine::neo6502 {

namespace {

constexpr int kCellWidth = 6;
constexpr int kCellHeight = 8;

} // namespace

void Display::reset() {
  pointer_ = {};
  pointer_id_ = 0;
  default_palette();
  foreground_ = 7;
  background_ = 0;
  write(kClear);
  sprites_drawn_ = 0;
  reset_sprites();
  draw_logo();
}

void Display::sync_state(emu::StateArchive& s) {
  s.section("display", 1, [&] {
    s.sync_array("cells", std::span(cells_));
    s.sync_array("continues", std::span(continues_));
    s.sync_array("user_font", std::span(user_font_));
    s.sync("cursor_x", cursor_x_);
    s.sync("cursor_y", cursor_y_);
    s.sync("foreground", foreground_);
    s.sync("background", background_);
    s.sync("cursor_shown", cursor_shown_);
    s.sync("keep", paint_.keep);
    s.sync("flip", paint_.flip);
    s.sync("solid", paint_.solid);
    s.sync("size", paint_.size);
    s.sync("mirror", paint_.mirror);
    s.sync_array("palette", std::span(palette_));
    s.sync("map", map_);
    s.sync("map_width", map_width_);
    s.sync("map_height", map_height_);
    s.sync("map_x", map_x_);
    s.sync("map_y", map_y_);
    for (Sprite& sprite : sprites_) {
      s.sync("drawn", sprite.drawn);
      s.sync("visible", sprite.visible);
      s.sync("x", sprite.x);
      s.sync("y", sprite.y);
      s.sync("centre_x", sprite.centre_x);
      s.sync("centre_y", sprite.centre_y);
      s.sync("size", sprite.size);
      s.sync("image", sprite.image);
      s.sync("address", sprite.address);
      s.sync("mirror", sprite.mirror);
      s.sync("anchor", sprite.anchor);
    }
    s.sync("sprites_drawn", sprites_drawn_);
    s.sync("turtle_sprite", turtle_sprite_);
    s.sync("turtle_angle", turtle_angle_);
    s.sync("turtle_colour", turtle_colour_);
    s.sync_array("turtle_picture", std::span(turtle_picture_));
    s.sync("turtle_shown", turtle_shown_);
    s.sync("turtle_id", turtle_id_);
    s.sync("turtle_turn", turtle_turn_);
    for (double* place : {&turtle_x_, &turtle_y_}) {
      auto bits = std::bit_cast<std::uint64_t>(*place);
      s.sync("turtle_place", bits);
      *place = std::bit_cast<double>(bits);
    }
    s.sync("pointer_x", pointer_.x);
    s.sync("pointer_y", pointer_.y);
    s.sync("pointer_shown", pointer_.shown);
    s.sync("pointer_id", pointer_id_);
    s.sync("shown_left", shown_left_);
    s.sync("shown_top", shown_top_);
    s.sync("shown_id", shown_id_);
  });
  if (s.is_reading()) {
    for (int colour = 0; colour < 256; ++colour) {
      mix_colour(colour);
    }
  }
}

std::uint8_t Display::define_character(int parameters) {
  const int code = memory_.read(parameters);
  if (code < 0xC0) {
    return 1;
  }
  for (int i = 0; i < 7; ++i) {
    user_font_[static_cast<std::size_t>((code & 0x3F) * 8 + i)] = memory_.read(parameters + i + 1);
  }
  return 0;
}

void Display::paint_cell(int x, int y) {
  if (x >= kColumns || y >= kRows) {
    return;
  }
  const int cell = cells_[static_cast<std::size_t>(x + y * kStride)];
  const int code = cell & 0xFF;
  const auto ink = static_cast<std::uint8_t>(cell >> 8 & 0x0F);
  const auto paper = static_cast<std::uint8_t>(cell >> 12 & 0x0F);
  // The columns leave two pixels over, one of them on the left.
  constexpr int kLeftEdge = (kWidth - kColumns * kCellWidth) / 2;
  for (int row = 0; row < kCellHeight; ++row) {
    int bits = 0;
    if (code >= 0xC0) {
      bits = user_font_[static_cast<std::size_t>((code & 0x3F) * 8 + row)];
    } else if (code >= 0x20 && code < 0x80) {
      bits = kFont[static_cast<std::size_t>((code - 0x20) * 8 + row)];
    }
    int at = kLeftEdge + x * kCellWidth + (y * kCellHeight + row) * kWidth;
    for (int column = 0; column < kCellWidth; ++column, bits <<= 1) {
      memory_.picture[static_cast<std::size_t>(at++)] = (bits & 0x80) != 0 ? ink : paper;
    }
  }
}

void Display::draw_cell(int x, int y, int code) {
  if (x < kColumns && y < kRows) {
    cells_[static_cast<std::size_t>(x + y * kStride)] =
        static_cast<std::uint16_t>((code & 0xFF) | foreground_ << 8 | background_ << 12);
    paint_cell(x, y);
  }
}

void Display::copy_cell(int from_x, int from_y, int to_x, int to_y) {
  cells_[static_cast<std::size_t>(to_x + to_y * kStride)] = cells_[static_cast<std::size_t>(from_x + from_y * kStride)];
  paint_cell(to_x, to_y);
}

void Display::clear_screen() {
  cursor_x_ = cursor_y_ = 0;
  if (sprites_in_use()) {
    for (std::uint8_t& pixel : memory_.picture) {
      pixel = static_cast<std::uint8_t>((pixel & 0xF0) | background_);
    }
  } else {
    memory_.picture.fill(background_);
  }
  cells_.fill(static_cast<std::uint16_t>(' ' | foreground_ << 8 | background_ << 12));
  continues_.fill(0);
  cursor_shown_ = true;
  paint_ = {};
}

std::uint8_t Display::set_cursor(int x, int y) {
  if (x < 0 || y < 0 || x >= kColumns || y >= kRows) {
    return 1;
  }
  cursor_x_ = static_cast<std::uint8_t>(x);
  cursor_y_ = static_cast<std::uint8_t>(y);
  return 0;
}

void Display::insert_line(int y) {
  if (y >= kRows) {
    return;
  }
  for (int to = kRows - 1; to != y; --to) {
    for (int x = 0; x < kColumns; ++x) {
      copy_cell(x, to - 1, x, to);
    }
    continues_[static_cast<std::size_t>(to)] = continues_[static_cast<std::size_t>(to - 1)];
  }
  for (int x = 0; x < kColumns; ++x) {
    draw_cell(x, y, ' ');
  }
  continues_[static_cast<std::size_t>(y)] = 0;
}

void Display::delete_line(int y) {
  if (y >= kRows) {
    return;
  }
  for (; y != kRows - 1; ++y) {
    for (int x = 0; x < kColumns; ++x) {
      copy_cell(x, y + 1, x, y);
    }
    continues_[static_cast<std::size_t>(y)] = continues_[static_cast<std::size_t>(y + 1)];
  }
  for (int x = 0; x < kColumns; ++x) {
    draw_cell(x, y, ' ');
  }
  continues_[static_cast<std::size_t>(y)] = 0;
}

void Display::clear_area(int x1, int y1, int x2, int y2) {
  x1 = std::min(kColumns - 1, x1);
  y1 = std::min(kRows - 1, y1);
  x2 = std::max(std::min(kColumns - 1, x2), x1);
  y2 = std::max(std::min(kRows - 1, y2), y1);
  for (int x = x1; x <= x2; ++x) {
    for (int y = y1; y <= y2; ++y) {
      draw_cell(x, y, ' ');
    }
  }
}

void Display::set_text_colours(int foreground, int background) {
  foreground_ = static_cast<std::uint8_t>(foreground & 0x0F);
  background_ = static_cast<std::uint8_t>(background & 0x0F);
}

void Display::reverse_cursor() {
  if (!cursor_shown_) {
    return;
  }
  // A pixel left of the letters: the firmware leaves out their edge here.
  for (int row = 0; row < kCellHeight; ++row) {
    int at = (row + cursor_y_ * kCellHeight) * kWidth + cursor_x_ * kCellWidth;
    for (int column = 0; column < kCellWidth; ++column) {
      memory_.picture[static_cast<std::size_t>(at++)] ^= foreground_;
    }
  }
}

int Display::line_end(int y) const {
  while (y < kRows - 1 && continues_[static_cast<std::size_t>(y)] != 0) {
    ++y;
  }
  return y;
}

void Display::delete_character() {
  const int last = line_end(cursor_y_);
  int x = cursor_x_;
  int y = cursor_y_;
  while (x != kColumns - 1 || y != last) {
    int next_x = x + 1;
    int next_y = y;
    if (next_x == kColumns) {
      next_x = 0;
      ++next_y;
    }
    copy_cell(next_x, next_y, x, y);
    x = next_x;
    y = next_y;
  }
  draw_cell(x, y, ' ');
}

void Display::insert_character() {
  int y = line_end(cursor_y_);
  int x = kColumns - 1;
  while (x != cursor_x_ || y != cursor_y_) {
    int before_x = x - 1;
    int before_y = y;
    if (before_x < 0) {
      --before_y;
      before_x = kColumns - 1;
    }
    copy_cell(before_x, before_y, x, y);
    x = before_x;
    y = before_y;
  }
  draw_cell(x, y, ' ');
}

void Display::write(int code) {
  switch (code) {
  case kLeft:
    cursor_x_ = static_cast<std::uint8_t>(cursor_x_ == 0 ? kColumns - 1 : cursor_x_ - 1);
    break;
  case kRight:
    cursor_x_ = static_cast<std::uint8_t>(cursor_x_ + 1 == kColumns ? 0 : cursor_x_ + 1);
    break;
  case kInsert:
    insert_character();
    break;
  case kBackspace:
    if (cursor_x_ == 0) {
      if (cursor_y_ == 0 || continues_[static_cast<std::size_t>(cursor_y_ - 1)] == 0) {
        return;
      }
      cursor_x_ = kColumns - 1;
      --cursor_y_;
    } else {
      --cursor_x_;
    }
    delete_character();
    break;
  case kTab:
    do {
      write(kRight);
    } while (cursor_x_ % 8 != 0);
    if (cursor_x_ == 0) {
      write(kDown);
    }
    break;
  case kLineFeed:
    if (++cursor_y_ == kRows) {
      --cursor_y_;
      delete_line(0);
    }
    break;
  case kClear:
    clear_screen();
    break;
  case kEnter:
    continues_[cursor_y_] = 0;
    cursor_x_ = 0;
    write(kLineFeed);
    break;
  case kDown:
    cursor_y_ = static_cast<std::uint8_t>((cursor_y_ + 1) % kRows);
    break;
  case kHome:
    cursor_x_ = cursor_y_ = 0;
    break;
  case kVerticalTab:
    do {
      write(kDown);
    } while (cursor_y_ % 8 != 0);
    break;
  case kUp:
    cursor_y_ = static_cast<std::uint8_t>((cursor_y_ + kRows - 1) % kRows);
    break;
  case kReverse:
    reverse_cursor();
    break;
  case kDelete:
    delete_character();
    break;
  default:
    if ((code >= ' ' && code < 127) || code >= 0xC0) {
      draw_cell(cursor_x_, cursor_y_, code);
      if (++cursor_x_ == kColumns) {
        continues_[cursor_y_] = 1;
        cursor_x_ = 0;
        write(kLineFeed);
      }
    } else if (code >= 0x80 && code < 0x90) {
      foreground_ = static_cast<std::uint8_t>(code & 0x0F);
    } else if (code >= 0x90 && code < 0xA0) {
      background_ = static_cast<std::uint8_t>(code & 0x0F);
    }
  }
}

void Display::print(std::string_view text) {
  for (const char c : text) {
    write(static_cast<std::uint8_t>(c));
  }
}

void Display::read_line(int address) {
  while (cursor_y_ < kRows - 1 && continues_[cursor_y_] != 0) {
    ++cursor_y_;
  }
  int first = cursor_y_;
  while (first > 0 && continues_[static_cast<std::size_t>(first - 1)] != 0) {
    --first;
  }
  int length = 0;
  for (int y = first; y <= cursor_y_; ++y) {
    for (int x = 0; x < kColumns && length < 255; ++x) {
      const int code = cells_[static_cast<std::size_t>(x + y * kStride)] & 0xFF;
      memory_.write(address + ++length, static_cast<std::uint8_t>(std::max<int>(code, ' ')));
    }
  }
  while (length > 0 && memory_.read(address + length) == ' ') {
    --length;
  }
  memory_.write(address, static_cast<std::uint8_t>(length));
  write(kEnter);
}

void Display::default_palette() {
  // With sprites in use the high nibble alone chooses the colour, unless it is nothing.
  for (int i = 0; i < 256; ++i) {
    const auto from = static_cast<std::size_t>((i < 16 ? i : i >> 4) * 3);
    set_palette(i, kDefaultPalette[from], kDefaultPalette[from + 1], kDefaultPalette[from + 2]);
  }
}

void Display::set_palette(int colour, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
  const auto at = static_cast<std::size_t>(colour & 0xFF) * 3;
  palette_[at] = r;
  palette_[at + 1] = g;
  palette_[at + 2] = b;
  mix_colour(colour & 0xFF);
}

void Display::mix_colour(int colour) {
  // The board keeps five bits of red and blue and six of green.
  const auto at = static_cast<std::size_t>(colour) * 3;
  const int r = palette_[at] >> 3;
  const int g = palette_[at + 1] >> 2;
  const int b = palette_[at + 2] >> 3;
  colours_[static_cast<std::size_t>(colour)] =
      0xFF000000U | static_cast<std::uint32_t>((r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2));
}

void Display::draw_logo() {
  set_palette(5, 255, 0, 255);
  set_palette(6, 0, 255, 255);
  set_palette(1, 255, 0, 0);
  const auto draw = [this](std::span<const std::uint8_t> data, std::uint8_t colour, int top) {
    const int bytes = data[0];
    const int rows = data[1];
    std::size_t from = 2;
    for (int y = 0; y < rows; ++y) {
      int at = kWidth / 2 - bytes * 4 + (top + y) * kWidth;
      for (int i = 0; i < bytes; ++i) {
        for (int bits = data[from++], bit = 0; bit < 8; ++bit, bits <<= 1, ++at) {
          if ((bits & 0x80) != 0) {
            memory_.picture[static_cast<std::size_t>(at)] = colour;
          }
        }
      }
    }
  };
  draw(kLogoPicture, 5, 8);
  draw(kLogoText, 6, 76);
  draw(kLogoOlimex, 1, 116);
}

bool Display::set_pointer(int id) {
  const bool known = id < kPointerCount;
  pointer_id_ = static_cast<std::uint8_t>(known ? id : 0);
  return known;
}

void Display::latch_pointer() {
  const int left = pointer_.x - kPointerSpots[static_cast<std::size_t>(pointer_id_ * 2)];
  const int top = pointer_.y - kPointerSpots[static_cast<std::size_t>(pointer_id_ * 2 + 1)];
  // Not where it would stick out at the left or the top, nor in the last sixteen columns.
  const bool shown =
      pointer_.shown && pointer_.x < kWidth && pointer_.y < kHeight && left >= 0 && left < kWidth - 16 && top >= 0;
  shown_left_ = static_cast<std::int16_t>(shown ? left : -1);
  shown_top_ = static_cast<std::int16_t>(top);
  shown_id_ = pointer_id_;
}

void Display::show_line(int y, std::span<std::uint32_t, kWidth> out) const {
  const std::uint8_t* from = &memory_.picture[static_cast<std::size_t>(y * kWidth)];
  for (std::uint32_t& pixel : out) {
    pixel = colours_[*from++];
  }
  const int row = y - shown_top_;
  if (shown_left_ < 0 || row < 0 || row >= 16) {
    return;
  }
  for (int column = 0; column < 16; ++column) {
    const std::uint8_t colour = kPointers[static_cast<std::size_t>(shown_id_ * 256 + row * 16 + column)];
    if (colour != 0xFF) {
      out[static_cast<std::size_t>(shown_left_ + column)] = colours_[colour];
    }
  }
}

} // namespace vitrine::neo6502
