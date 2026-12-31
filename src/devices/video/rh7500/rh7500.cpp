// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) PSI, kasami, partlyhuman and the contributors of LoopyMSE and Gloopy
// Derived from: Gloopy @ a87f853d21 src/video/{video,render}.cpp and vdp_local.h
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/video/rh7500/rh7500.h"

#include <algorithm>
#include <utility>

#include "common/least.h"

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kTiles = 0x40000;
constexpr std::uint32_t kObjects = 0x50000;
constexpr std::uint32_t kPalette = 0x51000;
constexpr std::uint32_t kCaptured = 0x52000;
constexpr std::uint32_t kControl = 0x58000;
constexpr std::uint32_t kFillRow = 0x5F000;
constexpr std::uint32_t kEnd = 0x60000;
constexpr std::uint32_t kSmall = 0x200; // of the last three memories
constexpr std::uint16_t kColorBits = 0x7FFF;

std::uint16_t word_at(std::span<const std::uint8_t> memory, std::size_t place) {
  return static_cast<std::uint16_t>(memory[place] << 8 | memory[place + 1]);
}
void put_word(std::span<std::uint8_t> memory, std::size_t place, std::uint16_t value) {
  memory[place] = static_cast<std::uint8_t>(value >> 8);
  memory[place + 1] = static_cast<std::uint8_t>(value);
}

// Characters lie in a grid eight wide. A tile or object that is larger than one takes its neighbours, and goes round
// at the grid's edge in each direction by itself. The place is in pixels of a byte.
constexpr std::uint32_t character_row(int character, int first_row, int y) {
  const int row = ((character >> 3) + first_row + (y >> 3)) & 0xFF;
  return static_cast<std::uint32_t>(row << 9 | (y & 7) << 3);
}
constexpr std::uint32_t character_column(int character, int x) {
  return static_cast<std::uint32_t>(((character + (x >> 3)) & 7) << 6 | (x & 7));
}

} // namespace

void Rh7500::reset(std::int64_t time) {
  bitmap_.fill(0);
  tiles_.fill(0);
  palette_.fill(0);
  captured_.fill(0);
  colors_.fill(0);
  for (std::size_t place = 0; place < objects_.size(); place += 4) { // out of sight
    put_word(objects_, place, 0);
    put_word(objects_, place + 2, 0x200);
  }
  mode_ = raster_ = last_read_ = 0;
  bitmaps_.fill(0);
  maps_.fill(0);
  display_.fill(0);
  compare_.fill(0);
  fill_.fill(0);
  line_rest_ = 0;
  line_ = -kPauseLines - 1;
  line_clocks_ = 0;
  line_start_ = time;
  compare_at_ = rise_at_ = fall_at_ = switch_at_ = convert_at_ = kNever;
  fallen_ = raster_low_ = captures_ = false;
  line_x_.fill(0);
  frame_y_.fill(0);
  frame_place_.fill(0);
  frame_shown_ = 0;
  kept_color_.fill(0);
  map_x_.fill(0);
  map_y_.fill(0);
  maps_shown_ = 0;
  split_count_.fill(0);
  color_split_count_ = 0;
  wide_drawn_ = wide_ = false;
  drawn_.fill(shown_color(0));
  shown_.fill(shown_color(0));
  begin_line(time);
}

// ---- time ----

void Rh7500::begin_line(std::int64_t time) {
  constexpr auto kWhole = static_cast<std::int32_t>(kFrameClocks / kLines);
  constexpr auto kRest = static_cast<std::int32_t>(kFrameClocks % kLines);
  constexpr int kRise = -20;
  line_start_ = time;
  line_rest_ += kRest;
  line_clocks_ = kWhole + (line_rest_ >= kLines ? 1 : 0);
  line_rest_ %= kLines;

  ++line_;
  if (line_ >= visible_lines()) {
    line_ -= kLines;
  }
  for (std::size_t index = 0; index < 2; ++index) {
    split_count_[index] = 0;
    map_x_[index] = maps_[1 + index * 2];
    map_y_[index] = maps_[2 + index * 2];
  }
  maps_shown_ = static_cast<std::uint8_t>(layers() & 3);
  color_split_count_ = 0;
  for (std::size_t index = 0; index < kBitmaps; ++index) {
    line_x_[index] = bitmaps_[index];
  }
  if (line_ == 0) {
    for (std::size_t index = 0; index < kBitmaps; ++index) {
      frame_y_[index] = bitmaps_[0x04 + index];
      frame_place_[index] = bitmaps_[0x08 + index];
    }
    frame_shown_ = static_cast<std::uint8_t>(layers() >> 2 & 15);
  }
  fallen_ = false;
  fall_at_ = kNever;
  rise_at_ = (raster_ & 3) == 3 && in_picture() ? time + clocks_to(kRise) : kNever;
  set_raster();
  plan_compare(time);
}

void Rh7500::end_line(Events& events) {
  const std::int64_t time = line_start_ + line_clocks_;
  if (in_picture()) {
    const bool captured = captures_ && line_ == (display_[5] & 0xFF);
    draw_line();
    events.third = events.third || (captured && third_enabled() && (compare_[0] & 0x10) == 0);
  }
  const bool drew = in_picture();
  begin_line(time);
  events.pause = events.pause || (drew && !in_picture() && (compare_[0] & 4) != 0);
}

// It is low through the picture's pause and, line by line, from just before a line's boundary until its picture.
void Rh7500::set_raster() {
  raster_low_ = (raster_ & 1) != 0 && (!in_picture() || ((raster_ & 2) != 0 && (rise_at_ != kNever || fallen_)));
}

// The interrupt comes one count after the column that it is compared with.
void Rh7500::plan_compare(std::int64_t time) {
  constexpr std::uint16_t kBoth = 0x82;
  compare_at_ = kNever;
  if ((compare_[0] & kBoth) != kBoth) {
    return;
  }
  const int column = (compare_[1] & 0x100) != 0 ? compare_[1] - 0x200 : compare_[1];
  if (column < kFirstCount || column > kLastCount) {
    return;
  }
  if (const std::int64_t at = line_start_ + clocks_to(column + 1); at >= time) {
    compare_at_ = at;
  }
}

std::int64_t Rh7500::due() const {
  return least(line_start_ + line_clocks_, compare_at_, rise_at_, fall_at_, switch_at_, convert_at_);
}

Rh7500::Events Rh7500::run_to(std::int64_t time) {
  Events events;
  for (std::int64_t at = due(); at <= time; at = due()) {
    if (compare_at_ == at) {
      compare_at_ = kNever;
      const bool everywhere = (compare_[0] & 0x20) == 0;
      events.compared = events.compared || everywhere || (static_cast<unsigned>(line_) & 0x1FF) == compare_[2];
    } else if (rise_at_ == at) {
      constexpr int kLead = 4; // of the chip's clocks
      rise_at_ = kNever;
      fall_at_ = line_start_ + line_clocks_ - (kLead * line_clocks_ + kClocks / 2) / kClocks;
      set_raster();
    } else if (fall_at_ == at) {
      fall_at_ = kNever;
      fallen_ = true;
      set_raster();
    } else if (switch_at_ == at) {
      switch_at_ = kNever;
      if ((raster_ & 3) == 3 && in_picture() && count_at(at) < 0 && rise_at_ == kNever && fall_at_ == kNever) {
        rise_at_ = line_start_ + clocks_to(0);
      }
      set_raster();
    } else if (convert_at_ == at) {
      convert_at_ = kNever;
      events.converted = true;
    } else {
      end_line(events);
    }
  }
  return events;
}

// A register is read at a time that may lie in the line before or after the one that the chip has come to.
std::uint16_t Rh7500::column(std::int64_t time) const {
  std::int64_t into = time - line_start_;
  if (into < 0) {
    into += line_clocks_;
  } else if (into >= line_clocks_) {
    into -= line_clocks_;
  }
  const int count = kFirstCount + static_cast<int>(into * kClocks / (4 * std::int64_t{line_clocks_}));
  return static_cast<std::uint16_t>(std::min(count, kLastCount) & 0x1FF);
}

std::uint16_t Rh7500::row(std::int64_t time) const {
  int line = line_;
  const int lines = visible_lines();
  if (time < line_start_) {
    line = line == lines - kLines ? lines - 1 : line - 1;
  } else if (time >= line_start_ + line_clocks_) {
    line = line == lines - 1 ? lines - kLines : line + 1;
  }
  return static_cast<std::uint16_t>(line & 0x1FF);
}

// The bitmaps' memory is held up while the chip fetches for its lines: of 20 clocks it holds it for 7, frees it for 2,
// holds it for 7 and frees it for 4. Four times round a line's boundary, or if it shows bitmaps twice there and twice
// later.
int Rh7500::bitmap_wait(std::int64_t time) const {
  constexpr std::int64_t kParts = 64;
  constexpr int kBurst = 20, kHeld = 7, kSecond = 9, kFreed = 16;
  constexpr int kFirst = -2, kLate = 306;
  constexpr int kMost = 5;
  const std::int64_t place = (time - line_start_) * kClocks * kParts / line_clocks_;
  const auto wait = [&](std::int64_t from, int bursts) {
    if (from < 0 || from >= std::int64_t{bursts} * kBurst * kParts) {
      return -1;
    }
    const std::int64_t into = from % (kBurst * kParts);
    const bool first = into < kHeld * kParts;
    if (!first && (into < kSecond * kParts || into >= kFreed * kParts)) {
      return 0;
    }
    const std::int64_t end = (first ? kHeld : kFreed) * kParts;
    return static_cast<int>((end - into) * line_clocks_ / (kClocks * kParts)) + 1;
  };
  const int lines = visible_lines();
  const int bursts = frame_shown_ != 0 ? 2 : 4;
  int clocks = -1;
  if (line_ >= -1 && line_ <= lines - 2) {
    clocks = wait(place - (kClocks + kFirst) * kParts, bursts);
  }
  if (clocks < 0 && in_picture()) {
    clocks = wait(place - kFirst * kParts, bursts);
  }
  if (clocks < 0 && in_picture() && frame_shown_ != 0) {
    clocks = wait(place - kLate * kParts, 2);
  }
  return std::clamp(clocks, 0, kMost);
}

int Rh7500::access_clocks(std::uint32_t offset, bool writes, std::int64_t time) const {
  constexpr int kWrite = 3, kRead = 4, kReadBitmap = 5, kReadTiles = 7;
  if (offset < kTiles) {
    return (writes ? kWrite : kReadBitmap) - (fill_[0] & 1) + bitmap_wait(time);
  }
  if (writes) {
    return kWrite;
  }
  return offset < kObjects ? kReadTiles : kRead;
}

// ---- memory and registers ----

std::uint16_t* Rh7500::find(std::uint32_t offset) {
  const std::size_t index = (offset & 0xFFF) / 2;
  const auto within = [index](auto& registers) { return index < registers.size() ? &registers[index] : nullptr; };
  switch (offset & 0xFF000) {
  case 0x59000:
    if ((offset & 0xFF8) == 0x30 || (offset & 0xFF8) == 0x40) { // one for all four
      return &bitmaps_[index & ~std::size_t{3}];
    }
    return within(bitmaps_);
  case 0x5A000:
    return within(maps_);
  case 0x5B000:
    return within(display_);
  case 0x5C000:
    return within(compare_);
  case 0x5E000:
    return within(fill_);
  default:
    return nullptr;
  }
}

std::uint16_t Rh7500::kept_bits(std::uint32_t offset) {
  constexpr std::array<std::uint16_t, 12> kBitmapBits = {0x1FF, 0x1FF, 0x1FF,  0x1FF, 0xFFFF, 0xFF,
                                                         0x7,   0,     0xFFFF, 0,     0xFFFF, 0};
  constexpr std::array<std::uint16_t, 18> kMapBits = {0xFF,   0xFFF,  0xFFF, 0xFFF, 0xFFF, 0xFFFF, 0xFFFF, 0,   0x7FFF,
                                                      0xFFFF, 0xFFFF, 0,     0,     0,     0,      0,      0x7F};
  constexpr std::array<std::uint16_t, 6> kDisplayBits = {0x7, 0xFFFF, 0xFF, 0x7FFF, 0x7FFF, 0xFFF};
  constexpr std::array<std::uint16_t, 3> kCompareBits = {0xFFFF, 0x1FF, 0x1FF};
  constexpr std::array<std::uint16_t, 3> kFillBits = {0x7, 0x1FF, 0xFF};
  const std::size_t index = (offset & 0xFFF) / 2;
  switch (offset & 0xFF000) {
  case 0x59000:
    return kBitmapBits[index / 4];
  case 0x5A000:
    return kMapBits[index];
  case 0x5B000:
    return kDisplayBits[index];
  case 0x5C000:
    return kCompareBits[index];
  default:
    return kFillBits[index];
  }
}

std::uint16_t Rh7500::read(std::uint32_t offset, std::int64_t time) {
  const std::uint32_t small = offset & (kSmall - 1);
  const bool is_small = (offset & 0xE00) == 0;
  if (offset < kTiles) {
    last_read_ = word_at(bitmap_, offset & (bitmap_.size() - 1));
  } else if (offset < kObjects) {
    last_read_ = word_at(tiles_, offset - kTiles);
  } else if (offset < kPalette) {
    last_read_ = is_small ? word_at(objects_, small) : last_read_;
  } else if (offset < kCaptured) {
    last_read_ = is_small ? word_at(palette_, small) : last_read_;
  } else if (offset < kControl) {
    last_read_ = offset < kCaptured + kSmall ? word_at(captured_, small) : last_read_;
  } else if (offset < kControl + 0x1000) {
    switch (offset & 0xFFF) {
    case 0:
      last_read_ = mode_;
      break;
    case 2:
      last_read_ = column(time);
      break;
    case 4:
      last_read_ = row(time);
      break;
    case 6: // only for writing
      break;
    default:
      last_read_ = 0;
      break;
    }
  } else if (offset < kEnd) {
    const std::uint16_t* place = find(offset);
    const bool hidden = offset == 0x5C000 || offset == 0x5E000;
    last_read_ = place == nullptr || hidden ? std::uint16_t{0} : *place;
  }
  return last_read_;
}

void Rh7500::write_byte(std::uint32_t offset, std::uint8_t value, std::int64_t time) {
  const bool lower = (offset & 1) != 0;
  if (offset < kTiles) {
    bitmap_[offset & (bitmap_.size() - 1)] = value;
    return;
  }
  const std::uint32_t even = offset & ~1U;
  std::uint16_t old = 0;
  if (even < kObjects) {
    old = word_at(tiles_, even - kTiles);
  } else if (even < kPalette) {
    old = word_at(objects_, even & (kSmall - 2));
  } else if (even < kCaptured) {
    old = word_at(palette_, even & (kSmall - 2));
  } else if (even == kControl) {
    old = mode_;
  } else if (const std::uint16_t* place = find(even); place != nullptr) {
    old = *place;
  }
  write(even, static_cast<std::uint16_t>(lower ? (old & 0xFF00) | value : (old & 0xFF) | value << 8), time);
}

void Rh7500::write(std::uint32_t offset, std::uint16_t value, std::int64_t time) {
  constexpr int kPaletteLate = 6; // quarters of a count from the write until the picture has it
  const std::uint32_t small = offset & (kSmall - 1);
  const bool is_small = (offset & 0xE00) == 0;
  if (offset < kTiles) {
    put_word(bitmap_, offset & (bitmap_.size() - 1), value);
  } else if (offset < kObjects) {
    put_word(tiles_, offset - kTiles, value);
  } else if (offset < kPalette) {
    if (is_small) {
      put_word(objects_, small, value);
    }
  } else if (offset < kCaptured) {
    if (is_small) {
      split_colors(kPaletteLate, time);
      colors_[small / 2] = value & kColorBits;
      put_word(palette_, small, colors_[small / 2]);
    }
  } else if (offset >= kFillRow && offset < kEnd) {
    fill_row(offset);
  } else if (offset >= kControl && offset < kFillRow) {
    write_control(offset, value, time);
  }
}

void Rh7500::write_control(std::uint32_t offset, std::uint16_t value, std::int64_t time) {
  constexpr int kConversion = 254;
  constexpr int kSwitch = 15;
  constexpr int kBackdropLate = 2;
  constexpr int kMapLatch = -10;
  switch (offset) {
  case 0x58000:
    mode_ = value & 0x3F;
    return;
  case 0x58006:
    captures_ = captures_ || (value & 1) != 0;
    if ((value & 2) != 0) {
      convert_at_ = time + kConversion;
    }
    return;
  case 0x58008:
    raster_ = value & 3;
    switch_at_ = time + kSwitch;
    return;
  case 0x5B006:
  case 0x5B008:
    split_colors(kBackdropLate, time);
    break;
  default:
    break;
  }
  std::uint16_t* place = find(offset);
  if (place == nullptr) {
    return;
  }
  *place = value & kept_bits(offset);
  switch (offset) {
  case 0x5A002:
  case 0x5A006:
    if (before(kMapLatch, time)) {
      map_x_[(offset & 4) >> 2] = *place;
    }
    break;
  case 0x5A004:
  case 0x5A008: {
    // Its tiles are fetched ahead of the beam: the first one that takes it is 11 pixels on, or up to seven more.
    constexpr int kAhead = 11 + 7;
    const std::size_t index = (offset & 8) >> 3;
    const int x = in_picture() ? (count_at(time) + kAhead) & ~7 : 0;
    if (x <= 0) {
      map_y_[index] = *place;
    } else if (split_count_[index] < kMostSplits) {
      splits_[index][split_count_[index]++] = {x, *place};
    }
    break;
  }
  case 0x5B002:
    if (before(kMapLatch, time)) {
      maps_shown_ = static_cast<std::uint8_t>(value & 3);
    }
    break;
  case 0x5C000:
  case 0x5C002:
    plan_compare(time);
    break;
  default:
    break;
  }
}

// Whatever is written there, a row of the bitmaps' memory gets the bits that a mask chooses.
void Rh7500::fill_row(std::uint32_t offset) {
  const std::size_t row = (offset & 0x3FE) >> 1;
  const auto mask = static_cast<std::uint8_t>(fill_[1]);
  const auto value = static_cast<std::uint8_t>(fill_[2] & mask);
  for (std::uint8_t& each : std::span(bitmap_).subspan(row * kWidth, kWidth)) {
    each = static_cast<std::uint8_t>((each & ~mask) | value);
  }
}

// Colours that change within the line: up to here it keeps the ones that it had.
void Rh7500::split_colors(int quarters, std::int64_t time) {
  if (!in_picture() || color_split_count_ == kMostColorSplits) {
    return;
  }
  const std::int64_t place = kFirstCount * 4 + (time - line_start_) * kClocks / line_clocks_ + quarters;
  if (place <= 0) {
    return;
  }
  const auto end = static_cast<std::int32_t>(std::min<std::int64_t>(place / 4, kWidth));
  if (color_split_count_ > 0 && color_splits_[color_split_count_ - 1].end >= end) {
    return;
  }
  color_splits_[color_split_count_++] = {end, {display_[4], display_[3]}, colors_};
}

// ---- drawing ----

Rh7500::MapPlace Rh7500::map_place() const {
  const int size = maps_[0] >> 1 & 3;
  MapPlace place{(size & 2) != 0 ? 32 : 64, (size & 1) != 0 ? 32 : 64, 0, 0};
  place.characters = static_cast<std::uint32_t>(place.columns * place.rows * 2);
  if ((maps_[0] & 1) == 0) { // each has its own
    place.second = place.characters;
    place.characters *= 2;
  }
  return place;
}

std::uint8_t Rh7500::tile_pixel(std::uint32_t start, std::uint32_t place, bool deep, std::uint8_t bank) const {
  if (deep) {
    return tiles_[(start + place) & 0xFFFF];
  }
  const std::uint8_t two = tiles_[(start + (place >> 1)) & 0xFFFF];
  const int color = (place & 1) != 0 ? two & 15 : two >> 4;
  return color == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(color | bank);
}

void Rh7500::draw_map(std::size_t index) {
  if ((maps_shown_ >> index & 1) == 0) {
    return;
  }
  const bool deep = index == 0 && (maps_[0] & 8) != 0;
  const int shift = 3 + (maps_[0] >> (index == 0 ? 6 : 4) & 3);
  const int size = 1 << shift;
  const MapPlace place = map_place();
  const std::uint32_t map = index == 0 ? 0 : place.second;
  const int first_row = deep ? 0 : maps_[0x10] * 2;
  const std::uint16_t banks = maps_[5 + index];
  const int most_x = place.columns * size - 1;
  const int most_y = place.rows * size - 1;

  int y = (line_ + map_y_[index]) & most_y;
  std::size_t split = 0;
  for (int at = 0; at < kWidth;) {
    while (split < split_count_[index] && at >= splits_[index][split].x) {
      y = (line_ + splits_[index][split++].value) & most_y;
    }
    const int x = (at + map_x_[index]) & most_x;
    int end = std::min(at + size - (x & (size - 1)), kWidth);
    if (split < split_count_[index]) {
      end = std::min(end, splits_[index][split].x);
    }
    const int entry_place = (y >> shift) * place.columns + (x >> shift);
    const std::uint16_t entry = word_at(tiles_, map + static_cast<std::uint32_t>(entry_place) * 2);
    const int character = entry & 0x7FF;
    const auto bank = static_cast<std::uint8_t>((banks >> ((entry >> 12 & 3) * 4) & 15) << 4);
    const int across = (entry & 0x4000) != 0 ? size - 1 : 0;
    const int down = (entry & 0x8000) != 0 ? size - 1 : 0;
    const std::uint32_t row = character_row(character, first_row, (y & (size - 1)) ^ down);
    Row& screen = screens_[entry >> 11 & 1];
    for (int column = x & (size - 1); at < end; ++at, ++column) {
      const std::uint32_t pixel = row | character_column(character, column ^ across);
      if (const std::uint8_t color = tile_pixel(place.characters, pixel, deep, bank); color != 0) {
        screen[static_cast<std::size_t>(at)] = color;
      }
    }
  }
}

void Rh7500::draw_bitmap(std::size_t index) {
  struct Shape {
    bool deep;
    bool by_columns; // scrolling goes round within one half, and its highest bit chooses the half
    bool by_rows;
    int width;
    int height;
  };
  static constexpr std::array<Shape, 8> kShapes = {{{true, false, true, 256, 256},
                                                    {true, false, false, 256, 512},
                                                    {false, false, true, 512, 256},
                                                    {false, true, false, 256, 512},
                                                    {false, false, false, 512, 512},
                                                    {true, false, true, 256, 256},
                                                    {true, false, false, 256, 512},
                                                    {true, false, false, 256, 512}}};
  constexpr int kLast = kWidth - 1;
  const auto reg = [this, index](std::size_t which) { return int{bitmaps_[which * 4 + index]}; };
  const int screens = layers() >> (8 + (index >> 1) * 2) & 3;
  const int control = reg(10);
  const bool keeps = (control & 0x100) != 0;
  const int top = reg(3);
  if ((frame_shown_ >> index & 1) == 0 || ((line_ - top) & 0x1FF) > reg(5) || (screens == 0 && !keeps)) {
    return;
  }
  const int left = frame_place_[index] - ((frame_place_[index] & 0x100) != 0 ? 0x200 : 0);
  const int width = reg(4) & 0xFF;
  const int first = std::max(0, left + (reg(4) >> 8));
  const int last = std::min(kLast, left + width);
  if (first > kLast || last < 0) {
    return;
  }

  const Shape& shape = kShapes[bitmaps_[0x18]];
  int y = (line_ + frame_y_[index] - top) & (shape.height - 1);
  y |= shape.by_rows ? frame_y_[index] & 0x100 : 0;
  const int half = shape.by_columns ? line_x_[index] & 0x100 : 0;
  const auto bank = static_cast<std::uint8_t>((bitmaps_[0x20] >> ((3 - index) * 4) & 15) << 4);
  const std::size_t start = static_cast<std::size_t>(y) << 8;
  // It works on one pixel more than it shows.
  Row line{};
  const int end = std::min(kLast, width + 1);
  for (int at = 0; at <= end; ++at) {
    const int x = ((at + line_x_[index]) & (shape.width - 1)) | half;
    if (shape.deep) {
      line[static_cast<std::size_t>(at)] = bitmap_[start + static_cast<std::size_t>(x)];
    } else {
      const std::uint8_t two = bitmap_[(start + static_cast<std::size_t>(x >> 1)) & (bitmap_.size() - 1)];
      const int color = (x & 1) != 0 ? two & 15 : two >> 4;
      line[static_cast<std::size_t>(at)] = color == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(color | bank);
    }
  }
  if (keeps) { // the last colour stands for a whole run, up to the next one that is below a limit
    const int bits = shape.deep ? 0xFF : 15;
    const int limit = control & bits;
    for (int at = 0; at <= end; ++at) {
      std::uint8_t& color = line[static_cast<std::size_t>(at)];
      if ((color & bits) == bits) {
        color = at != kLast ? kept_color_[index] : std::uint8_t{0xFF};
      } else if ((color & bits) < limit) {
        kept_color_[index] = color;
      }
    }
  }
  for (int at = first; at <= last; ++at) {
    const std::uint8_t color = line[static_cast<std::size_t>((at - left) & kLast)];
    if (color != 0) {
      if ((screens & 1) != 0) {
        screens_[1][static_cast<std::size_t>(at)] = color;
      }
      if ((screens & 2) != 0) {
        screens_[0][static_cast<std::size_t>(at)] = color;
      }
    }
  }
}

void Rh7500::draw_objects(unsigned layer) {
  static constexpr std::array<int, 4> kWidths = {8, 16, 16, 32};
  static constexpr std::array<int, 4> kHeights = {8, 16, 32, 32};
  constexpr unsigned kCount = 128;
  const unsigned screens = layers() >> (12 + layer * 2) & 3U;
  if ((layers() >> (6 + layer) & 1) == 0 || screens == 0) {
    return;
  }
  const std::uint16_t control = maps_[8];
  const bool deep = (control & 0x4000) != 0;
  const int first_row = deep ? 0 : maps_[0x10] * 2;
  const int upper = (control >> (layer == 0 ? 11 : 8) & 7) << 8;
  const std::uint32_t characters = map_place().characters;
  for (unsigned id = kCount; id-- > 0;) { // the first one lies on top
    if (((id - control) & 0xFF) / kCount != layer) {
      continue;
    }
    const std::uint16_t places = word_at(objects_, id * 4);
    const std::uint16_t entry = word_at(objects_, id * 4 + 2);
    const std::size_t size = entry >> 10 & 3;
    const int width = kWidths[size];
    const int height = kHeights[size];
    const int y = (line_ - ((places & 0xFF) | (entry >> 1 & 0x100))) & 0x1FF;
    if (y >= height) {
      continue;
    }
    const int character = places >> 8 | upper;
    const auto bank = static_cast<std::uint8_t>((maps_[9 + layer] >> ((entry >> 12 & 3) * 4) & 15) << 4);
    const int across = (entry & 0x4000) != 0 ? width - 1 : 0;
    const std::uint32_t row = character_row(character, first_row, (entry & 0x8000) != 0 ? height - 1 - y : y);
    for (int column = 0; column < width; ++column) {
      const int at = (entry + column) & 0x1FF;
      if (at >= kWidth) {
        continue;
      }
      const std::uint32_t pixel = row | character_column(character, column ^ across);
      if (const std::uint8_t color = tile_pixel(characters, pixel, deep, bank); color != 0) {
        if ((screens & 1) != 0) {
          screens_[1][static_cast<std::size_t>(at)] = color;
        }
        if ((screens & 2) != 0) {
          screens_[0][static_cast<std::size_t>(at)] = color;
        }
      }
    }
  }
}

void Rh7500::draw_line() {
  const std::uint16_t order = display_[2];
  const std::size_t lower = (order & 1) != 0 ? 0 : 2;
  const bool map_above = (order & 2) != 0;
  const int objects_place = order >> 2 & 3;
  const auto objects_at = [&](int place) {
    if (objects_place == place) {
      draw_objects(0);
    }
  };
  screens_[0].fill(0);
  screens_[1].fill(0);
  objects_at(3);
  draw_map(1);
  if (!map_above) {
    draw_map(0);
  }
  objects_at(2);
  draw_bitmap(lower + 1);
  draw_bitmap(lower);
  objects_at(1);
  draw_bitmap((lower ^ 2) + 1);
  draw_bitmap(lower ^ 2);
  if (map_above) {
    draw_map(0);
  }
  draw_objects(1);
  objects_at(0);

  const Colors colors = colors_;
  const std::array<std::uint16_t, 2> backdrops = {display_[4], display_[3]};
  int from = 0;
  for (std::uint32_t index = 0; index < color_split_count_; ++index) {
    const ColorSplit& split = color_splits_[index];
    colors_ = split.palette;
    display_[4] = split.backdrops[0];
    display_[3] = split.backdrops[1];
    compose(from, split.end);
    from = split.end;
  }
  colors_ = colors;
  display_[4] = backdrops[0];
  display_[3] = backdrops[1];
  compose(from, kWidth);
  if (line_ == (display_[5] & 0xFF)) {
    captures_ = false;
  }
}

Rh7500::Shade Rh7500::shade() const {
  const std::uint16_t control = display_[2];
  Shade shade;
  if ((control & 0x40) != 0) {
    shade.a = colors_;
    shade.a[0] = display_[4];
  }
  if ((control & 0x20) != 0) {
    if ((control & 0x10) != 0) {
      shade.b.fill(display_[3]);
    } else {
      shade.b = colors_;
      shade.b[0] = display_[3];
    }
  }
  return shade;
}

std::uint16_t Rh7500::mix(std::uint16_t a, std::uint16_t b, bool less, bool half) {
  constexpr int kMost = 31;
  int mixed = 0;
  for (int shift = 0; shift < 15; shift += 5) {
    const int first = a >> shift & kMost;
    const int second = b >> shift & kMost;
    const int value = (less ? first - second : first + second) >> (half ? 1 : 0);
    mixed |= std::clamp(value, 0, kMost) << shift;
  }
  return static_cast<std::uint16_t>(mixed);
}

void Rh7500::compose(int from, int to) {
  enum : std::uint8_t { kMix, kMixHalf, kFirstOnly, kBothBeside, kSecondAbove, kFirstAbove };
  const std::uint16_t control = display_[2];
  const std::uint16_t how = display_[0];
  const bool less = (control & 0x80) != 0;
  const Shade colors = shade();
  // The screen above lets the other one through where it has drawn nothing, or if it is off.
  const bool first_shows = (control & 0x40) != 0;
  const bool second_shows = (control & 0x30) == 0x20;
  const bool second_covers = (control & 0x30) == 0x30;
  std::array<std::uint16_t, kWidth> mixed{};
  std::uint32_t* out = &drawn_[static_cast<std::size_t>(line_) * kWideWidth];
  for (int x = from; x < to; ++x) {
    const auto at = static_cast<std::size_t>(x);
    const std::uint8_t first = screens_[0][at];
    const std::uint8_t second = screens_[1][at];
    std::uint16_t color = 0;
    std::uint16_t beside = 0;
    switch (how) {
    case kMix:
    case kMixHalf:
      beside = color = mix(colors.a[first], colors.b[second], less, how == kMixHalf);
      break;
    case kFirstOnly:
      beside = color = colors.a[first];
      break;
    case kBothBeside: // twice as many pixels: one of each screen
      beside = colors.a[first];
      color = colors.b[second];
      break;
    case kSecondAbove:
      beside = color = second_covers ? display_[3] : second != 0 && second_shows ? colors.b[second] : colors.a[first];
      break;
    case kFirstAbove:
      beside = color = first != 0 && first_shows ? colors.a[first] : colors.b[second];
      break;
    default:
      break;
    }
    mixed[at] = color;
    out[at * 2] = shown_color(beside);
    out[at * 2 + 1] = shown_color(color);
  }
  wide_drawn_ = wide_drawn_ || how == kBothBeside;
  if (captures_ && line_ == (display_[5] & 0xFF)) {
    capture(from, to, mixed);
  }
}

void Rh7500::capture(int from, int to, std::span<const std::uint16_t, kWidth> mixed) {
  const int how = display_[5] >> 8 & 3;
  for (int x = from; x < to; ++x) {
    const auto at = static_cast<std::size_t>(x);
    const std::uint8_t color = screens_[0][at];
    if (how == 0) {
      put_word(captured_, at * 2, mixed[at]);
    } else if (how == 1) {
      put_word(captured_, at * 2, color == 0 ? display_[4] : colors_[color]);
    } else {
      captured_[at] = color;
    }
  }
}

void Rh7500::finish_picture() {
  wide_ = std::exchange(wide_drawn_, false);
  if (wide_) {
    shown_ = drawn_;
    return;
  }
  for (std::size_t place = 0; place < static_cast<std::size_t>(kWidth) * kMostLines; ++place) {
    shown_[place] = drawn_[place * 2];
  }
}

void Rh7500::sync_state(emu::StateArchive& archive) {
  archive.section("rh7500", 1, [&] {
    archive.sync_array("bitmap", std::span(bitmap_));
    archive.sync_array("tiles", std::span(tiles_));
    archive.sync_array("objects", std::span(objects_));
    archive.sync_array("palette", std::span(palette_));
    archive.sync_array("captured", std::span(captured_));
    archive.sync("mode", mode_);
    archive.sync("raster", raster_);
    archive.sync_array("bitmaps", std::span(bitmaps_));
    archive.sync_array("maps", std::span(maps_));
    archive.sync_array("display", std::span(display_));
    archive.sync_array("compare", std::span(compare_));
    archive.sync_array("fill", std::span(fill_));
    archive.sync("last_read", last_read_);
    archive.sync("line_start", line_start_);
    archive.sync("line_clocks", line_clocks_);
    archive.sync("line_rest", line_rest_);
    archive.sync("line", line_);
    archive.sync("compare_at", compare_at_);
    archive.sync("rise_at", rise_at_);
    archive.sync("fall_at", fall_at_);
    archive.sync("switch_at", switch_at_);
    archive.sync("convert_at", convert_at_);
    archive.sync("fallen", fallen_);
    archive.sync("raster_low", raster_low_);
    archive.sync("captures", captures_);
    archive.sync_array("line_x", std::span(line_x_));
    archive.sync_array("frame_y", std::span(frame_y_));
    archive.sync_array("frame_place", std::span(frame_place_));
    archive.sync("frame_shown", frame_shown_);
    archive.sync_array("kept_color", std::span(kept_color_));
    archive.sync_array("map_x", std::span(map_x_));
    archive.sync_array("map_y", std::span(map_y_));
    archive.sync("maps_shown", maps_shown_);
    archive.sync_array("split_count", std::span(split_count_));
    for (auto& layer : splits_) {
      for (Split& split : layer) {
        archive.sync("split_x", split.x);
        archive.sync("split_value", split.value);
      }
    }
    archive.sync("color_split_count", color_split_count_);
    for (ColorSplit& split : color_splits_) {
      archive.sync("split_end", split.end);
      archive.sync_array("split_backdrops", std::span(split.backdrops));
      archive.sync_array("split_palette", std::span(split.palette));
    }
  });
  if (archive.is_reading()) {
    line_clocks_ = std::max(line_clocks_, 1);
    split_count_[0] = std::min<std::uint32_t>(split_count_[0], kMostSplits);
    split_count_[1] = std::min<std::uint32_t>(split_count_[1], kMostSplits);
    color_split_count_ = std::min<std::uint32_t>(color_split_count_, kMostColorSplits);
    line_ = std::clamp(line_, -kLines, kMostLines - 1);
    bitmaps_[0x18] &= 7;
    for (std::size_t index = 0; index < colors_.size(); ++index) {
      colors_[index] = word_at(palette_, index * 2);
    }
  }
}

} // namespace vitrine::devices
