// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) Bryan McPhail, Ernesto Corvi, Andrew Prime, Zsolt Vasvari
// Copyright (c) 2022-2026 Rupert Carmichael
// Derived from: MAME @ db241df3f0 src/mame/snk/neogeo_spr.cpp, src/mame/snk/neogeo_v.cpp, src/mame/snk/neogeo.cpp
// Derived from: Geolith @ bb25aaaa35 src/geo_lspc.c
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/video/snk_lspc/snk_lspc.h"

#include <algorithm>
#include <bit>
#include <limits>

namespace vitrine::devices {
namespace {

constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
constexpr int kDotCycles = 2;
constexpr int kFirstDot = 56; // the cycle of a line's first dot
constexpr int kTop = 16;      // the first line that is seen
constexpr int kBottom = kTop + SnkLspc::kHeight;
constexpr int kSyncLine = 256;

constexpr std::size_t kUpper = 0x8000; // where the memory has its second, quicker part
constexpr std::size_t kMemoryWords = kUpper + 0x800;
constexpr std::size_t kShrinks = 0x8000;
constexpr std::size_t kHeights = 0x8200;
constexpr std::size_t kPlaces = 0x8400;
constexpr std::size_t kLists = 0x8600;
constexpr std::size_t kListWords = 0x80;
constexpr std::size_t kMap = 0x7000;
constexpr std::size_t kMapBanks = 0x7500;
constexpr std::size_t kMapRows = 32;

constexpr unsigned kSprites = 382; // number 0 isn't used
constexpr unsigned kSpritesOnLine = 96;
constexpr unsigned kTileBytes = 128;
constexpr unsigned kCharacterBytes = 32;
constexpr std::uint16_t kBackdrop = 0xFFF;

// Which of a tile's sixteen dots are left at each width, the first in the high bit.
constexpr std::array<std::uint16_t, 16> kWidths = {0x0080, 0x0880, 0x0888, 0x2888, 0x288A, 0x2A8A, 0x2AAA, 0xAAAA,
                                                   0xAAEA, 0xBAEA, 0xBAEB, 0xBBEB, 0xBBEF, 0xFBEF, 0xFBFF, 0xFFFF};

// The console's L0 ROM: for each height, which of 256 lines are left, and then FFh. The lines come in a fixed order:
// the next height has one more, whose number is the height's with its bits turned round.
std::array<std::uint8_t, 0x10000> make_heights() {
  std::array<std::uint8_t, 0x10000> table{};
  std::array<bool, 256> left{};
  for (unsigned height = 0; height < 256; ++height) {
    constexpr unsigned kOrder = 0x11;
    unsigned added = 0;
    for (unsigned bit = 0; bit < 8; ++bit) {
      added |= ((height ^ kOrder) >> bit & 1) << (7 - bit);
    }
    left[added] = true;
    std::size_t at = std::size_t{height} * 256;
    for (unsigned line = 0; line < 256; ++line) {
      if (left[line]) {
        table[at++] = static_cast<std::uint8_t>(line);
      }
    }
    while (at < (std::size_t{height} + 1) * 256) {
      table[at++] = 0xFF;
    }
  }
  return table;
}

const std::array<std::uint8_t, 0x10000>& heights() {
  static const std::array<std::uint8_t, 0x10000> table = make_heights();
  return table;
}

// A byte's bits, the lowest first, each in a byte of its own.
constexpr std::array<std::uint64_t, 256> make_spread() {
  std::array<std::uint64_t, 256> table{};
  for (unsigned value = 0; value < 256; ++value) {
    for (unsigned bit = 0; bit < 8; ++bit) {
      table[value] |= static_cast<std::uint64_t>(value >> bit & 1) << (bit * 8);
    }
  }
  return table;
}
constexpr std::array<std::uint64_t, 256> kSpread = make_spread();

// Five resistors for each of the three colours, and two more to ground: the dark bit's and the shadow's.
constexpr std::array<double, 5> kResistors = {3900, 2200, 1000, 470, 220};
constexpr double kDarkResistor = 8200;
constexpr double kShadowResistor = 150;

std::array<std::array<std::uint8_t, 32>, 4> make_levels() {
  std::array<std::array<std::uint8_t, 32>, 4> levels{};
  double all = 0;
  for (const double resistor : kResistors) {
    all += 1 / resistor;
  }
  for (std::size_t kind = 0; kind < levels.size(); ++kind) {
    const double ground = ((kind & 1) != 0 ? 1 / kDarkResistor : 0) + ((kind & 2) != 0 ? 1 / kShadowResistor : 0);
    for (std::size_t value = 0; value < 32; ++value) {
      double on = 0;
      for (std::size_t bit = 0; bit < kResistors.size(); ++bit) {
        on += (value >> bit & 1) != 0 ? 1 / kResistors[bit] : 0;
      }
      levels[kind][value] = static_cast<std::uint8_t>(255 * on / (all + ground) + 0.5);
    }
  }
  return levels;
}

// The bits that number things of this size, which there may be fewer of than a power of two.
std::uint32_t mask_for(std::size_t bytes, unsigned each) {
  return bytes < each ? 0 : static_cast<std::uint32_t>(std::bit_ceil(bytes / each) - 1);
}

} // namespace

const std::array<SnkLspc::Point, 5> SnkLspc::kPoints = {{{29, &SnkLspc::to_vblank},
                                                         {kFirstDot, &SnkLspc::begin_picture_line},
                                                         {573, &SnkLspc::to_sprites},
                                                         {kFirstDot + kWidth * kDotCycles, &SnkLspc::end_picture_line},
                                                         {712, &SnkLspc::count_line}}};

SnkLspc::SnkLspc()
    : memory_(kMemoryWords), colors_(kColors), shown_(kColors), pixels_(static_cast<std::size_t>(kWidth) * kHeight) {
  power_on();
}

void SnkLspc::set_graphics(std::span<const std::uint8_t> sprites, std::span<const std::uint8_t> characters,
                           FixBanks banks) {
  constexpr std::uint32_t kFirstCharacters = 0xFFF;
  sprites_ = sprites;
  characters_ = characters;
  fix_banks_ = characters.size() > 0x20000 ? banks : FixBanks::None;
  sprite_mask_ = mask_for(sprites.size(), kTileBytes);
  character_mask_ = mask_for(characters.size(), kCharacterBytes);
  if (fix_banks_ == FixBanks::None) {
    character_mask_ &= kFirstCharacters;
  }
}

void SnkLspc::power_on() {
  std::ranges::fill(memory_, std::uint16_t{0});
  std::ranges::fill(colors_, std::uint16_t{0});
  std::ranges::fill(pixels_, 0xFF000000U);
  buffers_ = {};
  dots_ = {};
  time_ = line_time_ = 0;
  point_ = 0;
  line_ = counted_ = drawn_ = 0;
  bank_ = 0;
  shadow_ = false;
  show_all_colors();
  reset();
}

void SnkLspc::reset() {
  timer_end_ = kNever;
  timer_value_ = 0;
  address_ = step_ = 0;
  timer_control_ = 0;
  interrupts_ = kPowerOn;
  animation_speed_ = animation_left_ = animation_ = 0;
  animation_off_ = false;
  set_next();
}

// ---- time ----

void SnkLspc::set_next() {
  const std::int64_t point = line_time_ + (point_ < kPoints.size() ? kPoints[point_].cycle : kLineCycles);
  next_ = std::min(point, timer_end_);
}

void SnkLspc::run(int cycles) {
  time_ += cycles;
  while (time_ >= next_) {
    if (timer_end_ == next_) {
      timer_ends();
    } else if (point_ < kPoints.size()) {
      const auto happens = kPoints[point_].happens;
      ++point_;
      (this->*happens)();
    } else {
      line_time_ += kLineCycles;
      line_ = (line_ + 1) % kLines;
      point_ = 0;
    }
    set_next();
  }
}

void SnkLspc::to_vblank() {
  if (line_ == kBottom) {
    interrupts_ |= kVblank;
  } else if (line_ == kSyncLine) {
    step_animation();
  }
}

void SnkLspc::begin_picture_line() {
  drawn_ = 0;
  if (line_ >= kTop && line_ < kBottom) {
    dots_ = buffers_[static_cast<std::size_t>(line_ & 1)];
    draw_characters();
  }
}

// The buffers are two, so the sprites of a line are drawn while the second line before it is shown.
void SnkLspc::to_sprites() {
  const int ahead = line_ + 2;
  if (ahead >= kTop && ahead < kBottom) {
    draw_sprites(ahead);
  }
  if (line_ == kBottom && (timer_control_ & kLoadAtVblank) != 0) {
    load_timer();
  }
}

void SnkLspc::end_picture_line() { draw_until_now(); }

void SnkLspc::count_line() { counted_ = (line_ + 1) % kLines; }

// ---- the timer: in dots, to one past nought ----

void SnkLspc::load_timer() { timer_end_ = time_ + (static_cast<std::int64_t>(timer_value_) + 1) * kDotCycles; }

void SnkLspc::timer_ends() {
  if ((timer_control_ & kTimerInterrupts) != 0) {
    interrupts_ |= kTimer;
  }
  if ((timer_control_ & kLoadAtEnd) != 0) {
    timer_end_ += (static_cast<std::int64_t>(timer_value_) + 1) * kDotCycles;
  } else {
    timer_end_ = kNever;
  }
}

int SnkLspc::interrupt_level() const {
  if ((interrupts_ & kPowerOn) != 0) {
    return 3;
  }
  if ((interrupts_ & kTimer) != 0) {
    return 2;
  }
  return (interrupts_ & kVblank) != 0 ? 1 : 0;
}

// ---- registers ----

std::uint16_t SnkLspc::read(unsigned number) const {
  constexpr int kFirstNumber = 0x100; // of line 0; the last eight have F8h and on
  constexpr int kLastNumber = 0x1FF;
  switch (number & 3) {
  case 2:
    return step_;
  case 3: {
    int counter = counted_ + kFirstNumber;
    if (counter > kLastNumber) {
      counter -= kLines;
    }
    return static_cast<std::uint16_t>(counter << 7 | animation_);
  }
  default:
    return address_ < kMemoryWords ? memory_[address_] : memory_[kUpper | (address_ & 0x7FF)];
  }
}

void SnkLspc::write(unsigned number, std::uint16_t value) {
  switch (number & 7) {
  case 0:
    address_ = value;
    break;
  case 1:
    memory_[address_ < kUpper ? address_ : kUpper | (address_ & 0x7FF)] = value;
    address_ = static_cast<std::uint16_t>((address_ & kUpper) | ((address_ + step_) & (kUpper - 1)));
    break;
  case 2:
    step_ = value;
    break;
  case 3:
    set_mode(value);
    break;
  case 4:
    timer_value_ = (timer_value_ & 0xFFFF) | static_cast<std::uint32_t>(value) << 16;
    break;
  case 5:
    timer_value_ = (timer_value_ & 0xFFFF0000) | value;
    if ((timer_control_ & kLoadOnWrite) != 0) {
      load_timer();
      set_next();
    }
    break;
  case 6:
    interrupts_ &= static_cast<std::uint8_t>(~value);
    break;
  default: // the last is only of use to a set with 312 lines
    break;
  }
}

void SnkLspc::set_mode(std::uint16_t value) {
  constexpr std::uint16_t kAnimationOff = 0x08;
  animation_speed_ = static_cast<std::uint8_t>(value >> 8);
  animation_off_ = (value & kAnimationOff) != 0;
  timer_control_ = static_cast<std::uint8_t>(value & 0xF0);
}

void SnkLspc::step_animation() {
  if (animation_left_ == 0) {
    animation_left_ = animation_speed_;
    animation_ = (animation_ + 1) & 7;
  } else {
    --animation_left_;
  }
}

// ---- colours: they are looked up as a dot goes out ----

std::uint32_t SnkLspc::shown(std::uint16_t color) const {
  static const auto kLevels = make_levels();
  const auto& levels = kLevels[(color >> 15) | (shadow_ ? 2U : 0U)];
  const std::uint32_t red = levels[(color >> 14 & 1) | (color >> 7 & 0x1E)];
  const std::uint32_t green = levels[(color >> 13 & 1) | (color >> 3 & 0x1E)];
  const std::uint32_t blue = levels[(color >> 12 & 1) | (color << 1 & 0x1E)];
  return 0xFF000000U | red << 16 | green << 8 | blue;
}

void SnkLspc::show_all_colors() {
  std::ranges::transform(colors_, shown_.begin(), [this](std::uint16_t color) { return shown(color); });
}

void SnkLspc::write_color(unsigned index, std::uint16_t value) {
  const std::size_t at = bank_ | (index & 0xFFF);
  if (colors_[at] != value) {
    draw_until_now();
    colors_[at] = value;
    shown_[at] = shown(value);
  }
}

void SnkLspc::select_color_bank(bool second) {
  draw_until_now();
  bank_ = second ? kColors / 2 : 0;
}

void SnkLspc::set_shadow(bool on) {
  if (shadow_ != on) {
    draw_until_now();
    shadow_ = on;
    show_all_colors();
  }
}

void SnkLspc::set_picture(bool on) {
  if (picture_on_ != on) {
    draw_until_now();
    picture_on_ = on;
  }
}

void SnkLspc::draw_until_now() {
  if (line_ < kTop || line_ >= kBottom) {
    return;
  }
  const std::int64_t cycle = time_ - line_time_ - kFirstDot;
  const int end = static_cast<int>(std::clamp<std::int64_t>(cycle / kDotCycles, 0, kWidth));
  std::uint32_t* const out = &pixels_[static_cast<std::size_t>(line_ - kTop) * kWidth];
  for (; drawn_ < end; ++drawn_) {
    const std::uint16_t dot = dots_[static_cast<std::size_t>(drawn_)];
    out[drawn_] = picture_on_ ? shown_[bank_ | (dot != 0 ? dot : kBackdrop)] : 0xFF000000U;
  }
}

// ---- the characters ----

// More than 4096 characters: some boards take the bank from a list of rows, others from a map with six columns in a
// word. Both are in the memory after the map itself.
unsigned SnkLspc::character_bank(unsigned column, unsigned row) const {
  if (fix_banks_ == FixBanks::Characters) {
    const unsigned word = memory_[kMapBanks + ((row - 1) & 31) + kMapRows * (column / 6)];
    return (word >> (5 - column % 6) * 2 & 3) ^ 3;
  }
  constexpr std::size_t kNumbers = 0x80; // from the marks to the banks
  constexpr unsigned kMark = 0x0200;
  const unsigned wanted = (row - 2) & 31;
  unsigned bank = 0;
  unsigned at = 0;
  for (std::size_t entry = kMapBanks; at <= wanted; entry += 2) {
    const unsigned number = memory_[entry + kNumbers];
    if (memory_[entry] == kMark && number >> 8 == 0xFF) {
      bank = number & 3;
      ++at; // this row and the next
    }
    ++at;
  }
  return bank ^ 3;
}

void SnkLspc::draw_characters() {
  static constexpr std::array<std::size_t, 4> kColumns = {0x10, 0x18, 0x00, 0x08}; // a byte has two dots side by side
  if (characters_.empty() || !characters_on_) {
    return;
  }
  const auto row = static_cast<unsigned>(line_) >> 3;
  const unsigned row_bank = fix_banks_ == FixBanks::Rows ? character_bank(0, row) : 0;
  std::uint16_t* out = dots_.data();
  for (unsigned column = 0; column < kWidth / 8; ++column) {
    const unsigned entry = memory_[kMap + column * kMapRows + row];
    const unsigned bank = fix_banks_ == FixBanks::Characters ? character_bank(column, row) : row_bank;
    const std::uint32_t number = ((entry & 0xFFF) | bank << 12) & character_mask_;
    const std::size_t from = std::size_t{number} * kCharacterBytes + (static_cast<unsigned>(line_) & 7);
    const unsigned colors = entry >> 12 << 4;
    for (const std::size_t place : kColumns) {
      const unsigned pair = from + place < characters_.size() ? characters_[from + place] : 0U;
      if ((pair & 0x0F) != 0) {
        out[0] = static_cast<std::uint16_t>(colors | (pair & 0x0F));
      }
      if (pair >> 4 != 0) {
        out[1] = static_cast<std::uint16_t>(colors | pair >> 4);
      }
      out += 2;
    }
  }
}

// ---- the sprites ----

// Every sprite's place is looked at for each line, and the first 96 that are on it go into a list and are drawn, each
// over those before.
void SnkLspc::draw_sprites(int line) {
  constexpr unsigned kJoined = 0x40; // to the right of the one before, as high as it and at its height
  constexpr unsigned kAround = 0x1FF;
  buffers_[static_cast<std::size_t>(line & 1)].fill(0);
  if (!sprites_on_) {
    return;
  }
  std::uint16_t* const list = &memory_[kLists + static_cast<std::size_t>(line & 1) * kListWords];
  unsigned count = 0;
  unsigned left = 0;
  unsigned top = 0;
  unsigned tiles = 0;
  unsigned height = 0xFF;
  unsigned width = 0x0F;
  for (unsigned sprite = 1; sprite < kSprites; ++sprite) {
    const unsigned control = memory_[kHeights + sprite];
    const unsigned shrink = memory_[kShrinks + sprite];
    if ((control & kJoined) != 0) {
      left += width + 1;
    } else {
      left = memory_[kPlaces + sprite] >> 7;
      top = 0x200 - (control >> 7);
      tiles = control & 0x3F;
      height = shrink & 0xFF;
    }
    width = shrink >> 8 & 0x0F;
    const unsigned row = (static_cast<unsigned>(line) - top) & kAround;
    if (row >= tiles * 16) {
      continue;
    }
    if (count == kSpritesOnLine) {
      break;
    }
    list[count++] = static_cast<std::uint16_t>(sprite);
    draw_sprite(sprite, row | (tiles > 32 ? 0x200U : 0U), height, left & kAround, width);
  }
  std::fill(list + count, list + kSpritesOnLine + 1, std::uint16_t{0});
}

void SnkLspc::draw_sprite(unsigned sprite, unsigned row, unsigned height, unsigned left, unsigned shrink) {
  constexpr unsigned kRepeats =
      0x200; // 33 tiles and more: the shrunk picture again and again, every second one upside down
  constexpr unsigned kSpace = 0x200;
  constexpr unsigned kAcross = 0x01;
  constexpr unsigned kDown = 0x02;
  constexpr unsigned kFour = 0x04;
  constexpr unsigned kEight = 0x08;
  if (left >= kWidth && left + shrink < kSpace) {
    return;
  }

  // The second half of the 512 lines is the first upside down.
  bool lower = (row & 0x100) != 0;
  unsigned line = (row & 0xFF) ^ (lower ? 0xFFU : 0U);
  if ((row & kRepeats) != 0) {
    line %= (height + 1) * 2;
    if (line > height) {
      line = (height + 1) * 2 - 1 - line;
      lower = !lower;
    }
  }
  const unsigned source = heights()[height << 8 | line] ^ (lower ? 0x1FFU : 0U);

  const std::size_t entry = (std::size_t{sprite} << 6) + (source >> 4) * 2;
  const unsigned attributes = memory_[entry + 1];
  std::uint32_t tile = memory_[entry] | (attributes & 0xF0U) << 12;
  if (!animation_off_) {
    if ((attributes & kEight) != 0) {
      tile = (tile & ~7U) | animation_;
    } else if ((attributes & kFour) != 0) {
      tile = (tile & ~3U) | (animation_ & 3U);
    }
  }
  const unsigned tile_line = (source & 0x0F) ^ ((attributes & kDown) != 0 ? 0x0FU : 0U);
  const std::size_t from = std::size_t{tile & sprite_mask_} * kTileBytes + std::size_t{tile_line} * 4;
  if (from + 0x44 > sprites_.size()) {
    return;
  }

  // The left half of a tile is behind the right one, and the dots of each are the lowest bit first.
  const auto half = [this](std::size_t at) {
    return kSpread[sprites_[at]] | kSpread[sprites_[at + 2]] << 1 | kSpread[sprites_[at + 1]] << 2 |
           kSpread[sprites_[at + 3]] << 3;
  };
  const std::uint64_t first = half(from + 0x40);
  const std::uint64_t second = half(from);
  if ((first | second) == 0) {
    return;
  }
  const unsigned turned = (attributes & kAcross) != 0 ? 0x0FU : 0U;
  const auto colors = static_cast<std::uint16_t>(attributes >> 8 << 4);
  const unsigned kept = kWidths[shrink];
  auto& buffer = buffers_[static_cast<std::size_t>((line_ + 2) & 1)];
  unsigned x = left;
  for (unsigned dot = 0; dot < 16; ++dot) {
    if ((kept << dot & 0x8000) == 0) {
      continue;
    }
    const unsigned place = dot ^ turned;
    const auto value = static_cast<std::uint16_t>((place < 8 ? first : second) >> (place & 7) * 8 & 0x0F);
    if (value != 0 && x < kWidth) {
      buffer[x] = colors | value;
    }
    x = (x + 1) % kSpace;
  }
}

// ---- state ----

void SnkLspc::sync_state(emu::StateArchive& archive) {
  archive.section("snk_lspc", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("colors", std::span(colors_));
    archive.sync_array("pixels", std::span(pixels_));
    archive.sync_array("buffer0", std::span(buffers_[0]));
    archive.sync_array("buffer1", std::span(buffers_[1]));
    archive.sync_array("dots", std::span(dots_));
    archive.sync("time", time_);
    archive.sync("line_time", line_time_);
    archive.sync("timer_end", timer_end_);
    archive.sync("timer_value", timer_value_);
    archive.sync("point", point_);
    archive.sync("line", line_);
    archive.sync("counted", counted_);
    archive.sync("drawn", drawn_);
    archive.sync("address", address_);
    archive.sync("step", step_);
    archive.sync("bank", bank_);
    archive.sync("timer_control", timer_control_);
    archive.sync("interrupts", interrupts_);
    archive.sync("animation_speed", animation_speed_);
    archive.sync("animation_left", animation_left_);
    archive.sync("animation", animation_);
    archive.sync("animation_off", animation_off_);
    archive.sync("shadow", shadow_);
    archive.sync("sprites_on", sprites_on_);
    archive.sync("characters_on", characters_on_);
    archive.sync("picture_on", picture_on_);
  });
  if (archive.is_reading()) {
    show_all_colors();
    set_next();
  }
}

} // namespace vitrine::devices
