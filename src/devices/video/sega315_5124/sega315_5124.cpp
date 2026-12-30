// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/video/315_5124.cpp (see sega315_5124.h), copyright-holders Wilbert Pol,
// Enik Land

#include "devices/video/sega315_5124/sega315_5124.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr int kNameBit = 0x400; // of the name table's address, which the old chip takes from a register

[[nodiscard]] constexpr bool bit(unsigned value, unsigned number) { return (value >> number & 1) != 0; }

[[nodiscard]] constexpr std::uint32_t rgb(unsigned red, unsigned green, unsigned blue) {
  return 0xFF000000U | red << 16 | green << 8 | blue;
}

// The old chip's blue isn't in line with the other two.
constexpr std::array<unsigned, 4> kOldLevels = {0, 78, 160, 238};
constexpr std::array<unsigned, 4> kOldBlueLevels = {0, 98, 160, 238};
constexpr std::array<unsigned, 4> kNewLevels = {0, 89, 174, 255};
constexpr std::array<unsigned, 4> kGearLevels = {0, 68, 136, 204}; // the upper two of its four bits

// The old modes' sixteen colours, of the chip's own 64: two bits each of blue, green and red.
constexpr std::array<std::uint8_t, 16> kTmsColours = {0x00, 0x00, 0x08, 0x0C, 0x10, 0x30, 0x01, 0x3C,
                                                      0x02, 0x03, 0x05, 0x0F, 0x04, 0x33, 0x15, 0x3F};

} // namespace

Sega315Vdp::Sega315Vdp(Model model, bool pal)
    : model_(model), pal_(pal), timing_(model == Model::Sega315_5377 ? kGearTiming : Timing{}),
      wide_colours_(model == Model::Sega315_5377),
      pixels_(static_cast<std::size_t>(kVisibleWidth) * (pal ? 294U : 243U), 0xFF000000U) {
  const bool gear = model == Model::Sega315_5377;
  const auto& levels = old_chip() ? kOldLevels : gear ? kGearLevels : kNewLevels;
  const auto& blue_levels = old_chip() ? kOldBlueLevels : levels;
  for (std::size_t colour = 0; colour < levels_.size(); ++colour) {
    levels_[colour] = rgb(levels[colour & 3], levels[colour >> 2 & 3], blue_levels[colour >> 4]);
  }
  for (std::size_t colour = 0; colour < tms_colours_.size(); ++colour) {
    tms_colours_[colour] = levels_[kTmsColours[colour]];
  }
  power_on();
}

int Sega315Vdp::picture_start() const {
  constexpr int kMiddle = 192 / 2;
  const int first = kFirstVisibleLine + (pal_ ? 54 : 27); // with 192 lines
  return first + kMiddle - picture_lines_ / 2;
}

void Sega315Vdp::power_on() {
  vram_.fill(0);
  colours_.fill(0);
  reset();
}

void Sega315Vdp::reset() {
  registers_.fill(0);
  address_ = 0;
  access_ = 0;
  second_ = false;
  buffer_ = 0;
  status_ = 0;
  line_flag_ = line_flag_due_ = frame_flag_due_ = overflow_due_ = false;
  collision_x_ = kNone;
  mode_ = Mode::Graphics1;
  picture_lines_ = 192;
  column_ = kNone;
  sprite_pens_.fill(kNoPen);
  find_colours();
}

void Sega315Vdp::set_master_system(bool on) {
  wide_colours_ = model_ == Model::Sega315_5377 && !on;
  find_colours();
}

void Sega315Vdp::find_colours() {
  constexpr unsigned kNibble = 0x11; // four bits to eight
  for (std::size_t colour = 0; colour < kColours; ++colour) {
    if (wide_colours_) {
      const unsigned low = colours_[2 * colour];
      const unsigned high = colours_[2 * colour + 1];
      shown_colours_[colour] = rgb((low & 0x0F) * kNibble, (low >> 4) * kNibble, (high & 0x0F) * kNibble);
    } else {
      shown_colours_[colour] = levels_[colours_[colour] & 0x3FU];
    }
  }
}

// One of twelve bits waits for its second byte.
void Sega315Vdp::write_colour(std::uint8_t value) {
  if (!wide_colours_) {
    colours_[address_ % kColours] = value;
  } else if ((address_ & 1) != 0) {
    const std::size_t place = address_ % colours_.size();
    colours_[place - 1] = buffer_;
    colours_[place] = value;
  }
  find_colours();
}

// ---- the ports ----

void Sega315Vdp::write_data(std::uint8_t value, std::int64_t dot) {
  constexpr std::uint8_t kToColours = 3;
  run_to(dot);
  second_ = false;
  if (access_ == kToColours) {
    write_colour(value);
  } else {
    vram_[address_ % kVramSize] = value;
  }
  buffer_ = value;
  ++address_;
}

std::uint8_t Sega315Vdp::read_data(std::int64_t dot) {
  run_to(dot);
  second_ = false;
  const std::uint8_t value = buffer_;
  buffer_ = vram_[address_ % kVramSize];
  ++address_;
  return value;
}

// A first byte goes into the address at once, not with the second.
void Sega315Vdp::write_control(std::uint8_t value, std::int64_t dot) {
  run_to(dot);
  if (!second_) {
    second_ = true;
    address_ = static_cast<std::uint16_t>((address_ & 0xFF00) | value);
    return;
  }
  second_ = false;
  address_ = static_cast<std::uint16_t>((address_ & 0x00FF) | value << 8);
  access_ = value >> 6;
  if (access_ == 0) {
    buffer_ = vram_[address_ % kVramSize];
    ++address_;
  } else if (access_ == 2) {
    set_register(value & 0x0F, static_cast<std::uint8_t>(address_));
    access_ = 0;
  }
}

std::uint8_t Sega315Vdp::read_status(std::int64_t dot) {
  run_to(dot);
  second_ = false;
  const std::uint8_t value = status_;
  status_ = static_cast<std::uint8_t>(~kFlags);
  line_flag_ = false;
  return value;
}

std::uint8_t Sega315Vdp::read_line_counter(std::int64_t dot) {
  run_to(dot);
  const int line = dot_ >= timing_.counter ? line_ : (line_ + lines() - 1) % lines();
  return static_cast<std::uint8_t>(line - picture_start());
}

void Sega315Vdp::latch_dot_counter(std::int64_t dot) {
  constexpr int kZero = 46; // the dot at which it is nought
  run_to(dot);
  latched_dot_counter_ = static_cast<std::uint8_t>(((dot_ + kLineDots - 1) % kLineDots - kZero) >> 1);
}

void Sega315Vdp::set_register(std::size_t number, std::uint8_t value) {
  registers_[number] = value;
  if (number <= 1) {
    choose_mode();
  }
  column_ = kNone;
}

void Sega315Vdp::choose_mode() {
  const bool text = bit(registers_[1], 4);
  const bool bitmap = bit(registers_[0], 1);
  const bool blocks = bit(registers_[1], 3);
  picture_lines_ = 192;
  if (bit(registers_[0], 2)) {
    mode_ = Mode::Sega;
    if (!old_chip() && bitmap && text != blocks) {
      picture_lines_ = text ? 224 : 240;
    }
  } else if (text + bitmap + blocks <= 1) { // two at once leave the mode as it was
    mode_ = text ? Mode::Text : bitmap ? Mode::Graphics2 : blocks ? Mode::Multicolour : Mode::Graphics1;
  }
}

// ---- time ----

std::int64_t Sega315Vdp::next_event() const {
  return line_start() + (dot_ < timing_.flag        ? timing_.flag
                         : dot_ < timing_.line_flag ? timing_.line_flag
                                                    : kLineDots + timing_.flag);
}

// The next dot at which something changes by itself, which the drawing mustn't pass.
int Sega315Vdp::next_dot() const {
  int next = kLineDots;
  for (const int event : {timing_.line_flag, timing_.blank, timing_.flag, timing_.scroll}) {
    if (dot_ < event) {
      next = std::min(next, event);
    }
  }
  if (collision_x_ != kNone) {
    next = std::min(next, std::max(dot_ + 1, timing_.collision + collision_x_));
  }
  return next;
}

void Sega315Vdp::run_to(std::int64_t dot) {
  while (at_ < dot) {
    const int target = static_cast<int>(std::min<std::int64_t>(next_dot(), dot - line_start()));
    draw(dot_, target);
    at_ += target - dot_;
    dot_ = target;
    if (dot_ == kLineDots) {
      dot_ = 0;
      line_ = (line_ + 1) % lines();
      begin_line();
    } else {
      line_events();
    }
  }
}

void Sega315Vdp::line_events() {
  if (dot_ == timing_.scroll) {
    scroll_x_ = registers_[8];
  }
  if (dot_ == timing_.flag) {
    if (frame_flag_due_) {
      status_ |= kFrameFlag;
    }
    if (overflow_due_) {
      status_ = static_cast<std::uint8_t>((status_ & kFlags) | kOverflowFlag | overflow_number_);
    }
    frame_flag_due_ = overflow_due_ = false;
  }
  if (dot_ == timing_.blank) {
    blank_ = !bit(registers_[1], 6);
  }
  if (dot_ == timing_.line_flag && line_flag_due_) {
    line_flag_ = true;
    line_flag_due_ = false;
  }
  if (collision_x_ != kNone && dot_ >= timing_.collision + collision_x_) {
    if (!blank_) {
      status_ |= kCollisionFlag;
    }
    collision_x_ = kNone;
  }
}

void Sega315Vdp::begin_line() {
  constexpr int kSyncLines = 3;
  constexpr int kSpriteLinesBefore = 13; // sprites collide above the picture too
  // The lines of the vertical sync and the one after it have no pulse of their own.
  if (line_ == 0 || line_ > kSyncLines + 1) {
    ++sync_pulses_;
  }
  const int line = line_ - picture_start();
  if (line == 0) {
    scroll_y_ = registers_[9];
  }
  count_line(line);
  frame_flag_due_ = line == picture_lines_ + 1;
  column_ = kNone;
  if (line >= (picture_lines_ == 192 ? -kSpriteLinesBefore : 0) && line < picture_lines_) {
    find_sprites(line);
  }
}

// The line interrupt's counter goes down in the picture and one line beyond it.
void Sega315Vdp::count_line(int line) {
  if (line >= 0 && line <= picture_lines_ && line_counter_ != 0) {
    --line_counter_;
    return;
  }
  line_flag_due_ = line >= 0 && line <= picture_lines_;
  line_counter_ = registers_[10];
}

// ---- drawing ----

std::uint32_t Sega315Vdp::backdrop() const {
  const std::size_t colour = registers_[7] & 0x0FU;
  return mode_ == Mode::Sega ? shown_colours_[kColours / 2 + colour] : tms_colour(static_cast<std::uint8_t>(colour));
}

// The Game Gear has no sixteen fixed colours: its old modes take the second half of its own.
std::uint32_t Sega315Vdp::tms_colour(std::uint8_t pen) const {
  return model_ == Model::Sega315_5377 ? shown_colours_[kColours / 2 + pen] : tms_colours_[pen];
}

void Sega315Vdp::draw(int from, int to) {
  const int y = line_ - kFirstVisibleLine;
  from = std::max(from, kBorderDot);
  to = std::min(to, kBorderDot + kVisibleWidth);
  if (from >= to || y < 0 || y >= visible_lines()) {
    return;
  }
  std::uint32_t* row = &pixels_[static_cast<std::size_t>(y) * kVisibleWidth];
  const int line = line_ - picture_start();
  const bool border = blank_ || line < 0 || line >= picture_lines_;
  for (int dot = from; dot < to; ++dot) {
    const int x = dot - kPictureDot;
    row[dot - kBorderDot] = border || x < 0 || x >= kPictureWidth ? backdrop() : dot_colour(x);
  }
}

std::uint32_t Sega315Vdp::dot_colour(int x) {
  const std::uint8_t sprite = sprite_pens_[static_cast<std::size_t>(x)];
  if (mode_ != Mode::Sega) {
    constexpr int kTextMargin = 6;
    constexpr int kTextWidth = 240;
    const bool text = mode_ == Mode::Text;
    if (text && (x < kTextMargin || x >= kTextMargin + kTextWidth)) {
      return backdrop();
    }
    const int width = text ? 6 : 8;
    const int inside = text ? x - kTextMargin : x;
    if (inside / width != column_) {
      column_ = inside / width;
      fetch_tms_column(column_);
    }
    const std::uint8_t pen = sprite != kNoPen ? sprite : column_pens_[static_cast<std::size_t>(inside % width)];
    return pen != 0 ? tms_colour(pen) : backdrop();
  }
  constexpr int kUnscrolledLines = 16;
  constexpr int kHiddenColumn = 8;
  if (x < kHiddenColumn && bit(registers_[0], 5)) {
    return backdrop();
  }
  const int line = line_ - picture_start();
  const int scroll = bit(registers_[0], 6) && line < kUnscrolledLines ? 0 : scroll_x_;
  const int inside = x - (scroll & 7);
  std::uint8_t pen = 0;
  bool over = false;
  if (inside < 0) {
    pen = leftmost_pen();
  } else {
    if (inside / 8 != column_) {
      column_ = inside / 8;
      fetch_sega_column(column_);
    }
    pen = column_pens_[static_cast<std::size_t>(inside % 8)];
    over = column_over_ && (pen & 0x0F) != 0;
  }
  return shown_colours_[sprite != kNoPen && !over ? sprite : pen];
}

// Which tile is in a column, 0 to 31 from the left of the screen.
Sega315Vdp::Tile Sega315Vdp::sega_tile(int column) const {
  constexpr int kUnscrolledLines = 16;
  constexpr int kFirstUnscrolledColumn = 24;
  const int line = line_ - picture_start();
  const int scroll_x = bit(registers_[0], 6) && line < kUnscrolledLines ? 0 : scroll_x_;
  const int scroll_y = bit(registers_[0], 7) && column >= kFirstUnscrolledColumn ? 0 : scroll_y_;
  const bool tall = picture_lines_ != 192;
  const int y = (line + scroll_y) % (tall ? 256 : 224);
  const int table = tall ? (registers_[2] & 0x0C) << 10 | 0x0700 : (registers_[2] & 0x0E) << 10;
  int row = y / 8 * 64;
  if (old_chip() && !bit(registers_[2], 0)) {
    row &= ~kNameBit;
  }
  const int name = table + row + ((column - (scroll_x >> 3)) & 0x1F) * 2;
  const unsigned entry = at(name) | static_cast<unsigned>(at(name + 1)) << 8;
  const int inside = y & 7;
  return {static_cast<int>(entry & 0x1FF), bit(entry, 10) ? 7 - inside : inside, bit(entry, 9), bit(entry, 12),
          static_cast<std::uint8_t>(bit(entry, 11) ? 0x10 : 0)};
}

void Sega315Vdp::fetch_sega_column(int column) {
  const Tile tile = sega_tile(column);
  // The old chip has the registers of its other modes in the way here too.
  const int low_mask = old_chip() ? registers_[3] << 1 | 1 : 0x1FF;
  const int high_mask = old_chip() ? (registers_[4] & 7) << 6 | 0x3F : 0x1FF;
  const int low = (tile.number & low_mask) * 32 + tile.row * 4;
  const int high = (tile.number & high_mask) * 32 + tile.row * 4;
  const std::array<std::uint8_t, 4> planes = {at(low), at(low + 1), at(high + 2), at(high + 3)};
  for (unsigned dot = 0; dot < 8; ++dot) {
    const unsigned shift = tile.mirrored ? dot : 7 - dot;
    unsigned pen = tile.colours;
    for (unsigned plane = 0; plane < planes.size(); ++plane) {
      pen |= (static_cast<unsigned>(planes[plane]) >> shift & 1U) << plane;
    }
    column_pens_[dot] = static_cast<std::uint8_t>(pen);
  }
  column_over_ = tile.over;
}

// The dots before the first whole column have the first colour of either sixteen. Which one goes by a dot of tile 100h,
// as a test program by sverx showed.
std::uint8_t Sega315Vdp::leftmost_pen() const {
  constexpr int kTile = 0x100;
  constexpr unsigned kDot = 3;
  const int row = (sega_tile(0).row - 1) & 7;
  return bit(at(kTile * 32 + row * 4 + 1), kDot) ? 0x10 : 0;
}

void Sega315Vdp::fetch_tms_column(int column) {
  const int line = line_ - picture_start();
  const int names = (registers_[2] & 0x0F) << 10;
  const int patterns = (registers_[4] & 7) << 11;
  const int row = line & 7;
  std::uint8_t pattern = 0;
  std::uint8_t colours = registers_[7];
  if (mode_ == Mode::Text) {
    pattern = at(patterns + at(names + line / 8 * 40 + column) * 8 + row);
  } else {
    const int name = at(names + line / 8 * 32 + column);
    if (mode_ == Mode::Graphics1) {
      pattern = at(patterns + name * 8 + row);
      colours = at((registers_[3] << 6) + name / 8);
    } else if (mode_ == Mode::Graphics2) {
      const int number = (line & 0xC0) << 2 | name;
      const int pattern_mask = (registers_[4] & 3) << 8 | 0xFF;
      const int colour_mask = (registers_[3] & 0x7F) << 3 | 7;
      pattern = at(((registers_[4] & 4) << 11) + (number & pattern_mask) * 8 + row);
      colours = at(((registers_[3] & 0x80) << 6) + (number & colour_mask) * 8 + row);
    } else {
      constexpr std::uint8_t kHalves = 0xF0;
      pattern = kHalves;
      colours = at(patterns + name * 8 + (line / 4 & 7));
    }
  }
  for (unsigned dot = 0; dot < 8; ++dot) {
    column_pens_[dot] = bit(pattern, 7 - dot) ? colours >> 4 : colours & 0x0F;
  }
}

// ---- the sprites ----

void Sega315Vdp::find_sprites(int line) {
  sprite_pens_.fill(kNoPen);
  if (mode_ == Mode::Sega) {
    find_sega_sprites(line);
  } else if (mode_ != Mode::Text) {
    find_tms_sprites(line);
  }
}

// An earlier sprite's dot stays on top, and two on one spot are a collision.
void Sega315Vdp::lay_dot(int x, std::uint8_t pen) {
  constexpr int kHiddenColumn = 8;
  if (x < 0 || x >= kPictureWidth) {
    return;
  }
  std::uint8_t& there = sprite_pens_[static_cast<std::size_t>(x)];
  if (there == kNoPen) {
    there = pen;
  } else if (!(bit(registers_[0], 5) && x < kHiddenColumn)) {
    collision_x_ = collision_x_ == kNone ? x : std::min(collision_x_, x);
  }
}

void Sega315Vdp::overflow(int line, int number) {
  if (line >= 0 && (status_ & kFrameFlag) == 0) {
    overflow_due_ = true;
    overflow_number_ = static_cast<std::uint8_t>(number & 0x1F);
  }
}

namespace {

// The line of a sprite that the beam is on, if it is: the chip looks for it a line early, and halves both places when
// sprites are doubled.
[[nodiscard]] int sprite_line(int line, int y, bool doubled) {
  constexpr int kFirstAbove = 240; // from here on a sprite is above the screen
  if (y >= kFirstAbove) {
    y -= 256;
  }
  return doubled ? ((line - 1) >> 1) - (y >> 1) : line - 1 - y;
}

constexpr int kEnd = 0xD0; // a sprite there is the last

} // namespace

void Sega315Vdp::find_sega_sprites(int line) {
  constexpr int kSprites = 64;
  constexpr int kMost = 8; // on a line
  constexpr int kOldMostDoubled = 4;
  const int height = bit(registers_[1], 1) ? 16 : 8;
  const bool doubled = bit(registers_[1], 0);
  const int places = (registers_[5] & 0x7E) << 7;
  const int others = places + (old_chip() && !bit(registers_[5], 0) ? 0 : 0x80);
  int found = 0;
  for (int sprite = 0; sprite < kSprites; ++sprite) {
    const int y = at(places + sprite);
    if (picture_lines_ == 192 && y == kEnd) {
      return;
    }
    const int row = sprite_line(line, y, doubled && found < kMost);
    if (row < 0 || row >= height) {
      continue;
    }
    if (found == kMost) {
      constexpr int kLastCounted = 14;
      overflow(line, sprite < kLastCounted ? (sprite + 1) / 2 : sprite / 2);
      return;
    }
    const int x = at(others + sprite * 2) - (bit(registers_[0], 3) ? 8 : 0);
    int tile = at(others + sprite * 2 + 1);
    if (old_chip()) {
      tile &= (registers_[6] & 3) << 6 | 0x3F;
    }
    tile |= bit(registers_[6], 2) ? 0x100 : 0;
    if (height == 16) {
      tile = (tile & ~1) | row / 8;
    }
    const int pattern = tile * 32 + (row & 7) * 4;
    const int scale = doubled && (!old_chip() || found < kOldMostDoubled) ? 2 : 1;
    for (int dot = 0; dot < 8 * scale; ++dot) {
      unsigned pen = 0;
      for (int plane = 0; plane < 4; ++plane) {
        pen |= (static_cast<unsigned>(at(pattern + plane)) >> (7 - dot / scale) & 1U) << plane;
      }
      if (pen != 0) {
        lay_dot(x + dot, static_cast<std::uint8_t>(pen | 0x10));
      }
    }
    ++found;
  }
}

void Sega315Vdp::find_tms_sprites(int line) {
  constexpr int kSprites = 32;
  constexpr int kMost = 4;
  constexpr int kEarly = 32; // a sprite may be moved to the left
  const int height = bit(registers_[1], 1) ? 16 : 8;
  const bool doubled = bit(registers_[1], 0);
  const int scale = doubled ? 2 : 1;
  int found = 0;
  for (int sprite = 0; sprite < kSprites; ++sprite) {
    const int place = ((registers_[5] & 0x7F) << 7) + sprite * 4;
    const int y = at(place);
    if (y == kEnd) {
      return;
    }
    const int row = sprite_line(line, y, doubled);
    if (row < 0 || row >= height) {
      continue;
    }
    if (found == kMost) {
      overflow(line, sprite);
      return;
    }
    ++found;
    const std::uint8_t flags = at(place + 3);
    const int x = at(place + 1) - (bit(flags, 7) ? kEarly : 0);
    const int name = height == 16 ? at(place + 2) & 0xFC : at(place + 2);
    const int pattern = ((registers_[6] & 7) << 11) + name * 8 + row;
    const std::uint8_t pen = flags & 0x0F;
    for (int dot = 0; pen != 0 && dot < height * scale; ++dot) {
      const int column = dot / scale;
      if (bit(at(pattern + column / 8 * 16), 7U - static_cast<unsigned>(column % 8))) {
        lay_dot(x + dot, pen);
      }
    }
  }
}

void Sega315Vdp::sync_state(emu::StateArchive& archive) {
  archive.section("sega315_5124", 1, [&] {
    archive.sync_array("vram", std::span(vram_));
    archive.sync_array("colours", std::span(colours_));
    archive.sync_array("registers", std::span(registers_));
    archive.sync("address", address_);
    archive.sync("access", access_);
    archive.sync("second", second_);
    archive.sync("buffer", buffer_);
    archive.sync("status", status_);
    archive.sync("line_flag", line_flag_);
    archive.sync("mode", mode_);
    archive.sync("picture_lines", picture_lines_);
    archive.sync("at", at_);
    archive.sync("line", line_);
    archive.sync("dot", dot_);
    archive.sync("sync_pulses", sync_pulses_);
    archive.sync("line_counter", line_counter_);
    archive.sync("latched_dot_counter", latched_dot_counter_);
    archive.sync("scroll_x", scroll_x_);
    archive.sync("scroll_y", scroll_y_);
    archive.sync("blank", blank_);
    archive.sync("frame_flag_due", frame_flag_due_);
    archive.sync("line_flag_due", line_flag_due_);
    archive.sync("overflow_due", overflow_due_);
    archive.sync("overflow_number", overflow_number_);
    archive.sync("collision_x", collision_x_);
    archive.sync("column", column_);
    archive.sync_array("column_pens", std::span(column_pens_));
    archive.sync("column_over", column_over_);
    archive.sync_array("sprite_pens", std::span(sprite_pens_));
  });
  if (archive.is_reading()) {
    find_colours();
  }
}

} // namespace vitrine::devices
