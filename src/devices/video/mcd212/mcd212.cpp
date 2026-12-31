// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/philips/mcd212.cpp, Copyright (c) Ryan Holtz

#include "devices/video/mcd212/mcd212.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kColorMask = 0xFCFCFC;
constexpr std::uint32_t kOpaque = 0xFF000000;
constexpr std::uint32_t kDark = 0x101010; // black, as the planes have it

// How a plane is coded.
constexpr unsigned kClut8 = 1;  // plane A
constexpr unsigned kRgb555 = 1; // plane B, which takes the other half of each dot out of plane A's memory
constexpr unsigned kClut7 = 3;
constexpr unsigned kClut77 = 4;
constexpr unsigned kDyuv = 5;
constexpr unsigned kClut4 = 11;

// The sixteen colours of the backdrop and the cursor.
constexpr std::uint32_t simple_color(unsigned index) {
  const std::uint32_t level = (index & 8) != 0 ? 0xF9 : 0x7B;
  return kOpaque | ((index & 4) != 0 ? level << 16 : 0) | ((index & 2) != 0 ? level << 8 : 0) |
         ((index & 1) != 0 ? level : 0);
}

constexpr std::uint8_t clamp_level(int value) { return static_cast<std::uint8_t>(std::clamp(value, 0, 255)); }

constexpr std::array<std::uint8_t, 16> kDeltas = {0, 1, 4, 9, 16, 27, 44, 79, 128, 177, 212, 229, 240, 247, 252, 255};

// The decoder gives out the seven upper bits of each colour. The sums are rounded down, below zero as well.
std::uint32_t dyuv_color(int y, int u, int v) {
  constexpr unsigned kEven = 0xFE;
  const int red = y + ((351 * (v - 128)) >> 8);
  const int green = y + ((-86 * (u - 128) - 179 * (v - 128)) >> 8);
  const int blue = y + ((444 * (u - 128)) >> 8);
  return (clamp_level(red) & kEven) << 16 | (clamp_level(green) & kEven) << 8 | (clamp_level(blue) & kEven);
}

// A plane's level by its weight, 0 to 63, before the two planes go together.
constexpr auto kWeighted = [] {
  std::array<std::array<std::int16_t, 256>, 64> table{};
  for (int weight = 0; weight < 64; ++weight) {
    for (int level = 0; level < 256; ++level) {
      table[static_cast<std::size_t>(weight)][static_cast<std::size_t>(level)] =
          static_cast<std::int16_t>(((level - 16) * weight) >> 6);
    }
  }
  return table;
}();
// The planes' sum, from the range 16 to 235 to the full one. The least is two levels of 0 at their full weight.
constexpr int kLeastSum = -32;
constexpr auto kFullRange = [] {
  std::array<std::uint8_t, 512> table{};
  for (int place = 0; place < static_cast<int>(table.size()); ++place) {
    const int mixed = clamp_level(place + kLeastSum + 16);
    table[static_cast<std::size_t>(place)] = static_cast<std::uint8_t>(clamp_level(((mixed - 16) * 298 + 128) >> 8));
  }
  return table;
}();

} // namespace

Mcd212::Mcd212(Plane first, Plane second) : memory_{first, second} { reset(); }

void Mcd212::reset() {
  status_ = {};
  control_ = {};
  display_control_ = {};
  video_start_ = {};
  display_decoder_ = {};
  line_list_start_ = {};
  line_list_ = {};
  colors_ = {};
  coding_method_ = 0;
  transparency_ = 0;
  plane_order_ = 0;
  color_bank_ = {};
  transparent_color_ = {};
  mask_color_ = {};
  dyuv_start_ = {};
  cursor_position_ = 0;
  cursor_control_ = 0;
  cursor_pattern_ = {};
  matte_ = {};
  backdrop_ = 0;
  mosaic_ = {};
  weight_ = {};
  blink_time_ = 0;
  blinks_ = false;
  picture_.fill(simple_color(0));
  work_out_mattes();
}

// ---- the registers ----

std::uint16_t Mcd212::peek(std::uint32_t offset) const {
  const std::size_t plane = (offset & 0x10) != 0 ? 0 : 1; // the second one's come first
  switch (offset & 0xE) {
  case 0x0:
    return status_[plane];
  case 0x2:
    return display_control_[plane];
  case 0x4:
    return video_start_[plane];
  case 0x8:
    return display_decoder_[plane];
  case 0xA:
    return static_cast<std::uint16_t>(line_list_[plane]);
  default:
    return 0;
  }
}

std::uint16_t Mcd212::read(std::uint32_t offset) {
  const std::uint16_t value = peek(offset);
  if ((offset & 0x1E) == 0) { // the second status: its interrupts are taken away with it
    status_[1] &= static_cast<std::uint8_t>(~kInterrupts);
  }
  return value;
}

void Mcd212::write(std::uint32_t offset, std::uint16_t value, std::uint16_t mask) {
  const std::size_t plane = (offset & 0x10) != 0 ? 0 : 1;
  const auto combine = [value](std::uint32_t before, unsigned bits) {
    return static_cast<std::uint16_t>((before & ~bits) | (value & bits));
  };
  switch (offset & 0xE) {
  case 0x0:
    control_[plane] = combine(control_[plane], mask);
    break;
  case 0x2:
    display_control_[plane] = combine(display_control_[plane], mask & 0xFF00U);
    break;
  case 0x4:
    video_start_[plane] = combine(video_start_[plane], mask);
    break;
  case 0x8:
    display_decoder_[plane] = combine(display_decoder_[plane], mask);
    break;
  case 0xA:
    line_list_[plane] = (line_list_[plane] & 0xFFFF0000U) | combine(line_list_[plane], mask);
    break;
  default:
    break;
  }
}

void Mcd212::set_video_start(std::size_t plane, std::uint32_t address) {
  video_start_[plane] = static_cast<std::uint16_t>(address);
  display_control_[plane] = static_cast<std::uint16_t>((display_control_[plane] & 0xFFC0U) | (address >> 16 & 0x3F));
}

void Mcd212::set_line_list(std::size_t plane, std::uint32_t address) {
  line_list_start_[plane] = static_cast<std::uint16_t>(address);
  display_decoder_[plane] = static_cast<std::uint16_t>((display_decoder_[plane] & 0xFFC0U) | (address >> 16 & 0x3F));
}

void Mcd212::set_display(std::size_t plane, std::uint32_t value) {
  display_decoder_[plane] = static_cast<std::uint16_t>((display_decoder_[plane] & 0xF0FFU) | (value & 0x0F) << 8);
  display_control_[plane] = static_cast<std::uint16_t>((display_control_[plane] & 0xF7FFU) | (value & 0x10) << 7);
}

// ---- the lists ----

std::uint32_t Mcd212::command(std::size_t plane, std::uint32_t address) const {
  return static_cast<std::uint32_t>(byte(plane, address)) << 24 |
         static_cast<std::uint32_t>(byte(plane, address + 1)) << 16 |
         static_cast<std::uint32_t>(byte(plane, address + 2)) << 8 | byte(plane, address + 3);
}

void Mcd212::begin_picture() {
  status_[0] &= 0x7F;
  read_picture_lists();
  for (std::size_t plane = 0; plane < 2; ++plane) {
    line_list_[plane] = (display_decoder_[plane] & 0x3FU) << 16 | line_list_start_[plane];
  }
  blink();
}

// Both planes' lists before a picture, the second's command always first. Where they begin tells the field.
void Mcd212::read_picture_lists() {
  constexpr int kCommandsInLine = 120;
  const std::uint32_t start = (status_[0] & kField) == 0 ? 0x400 : 0x404;
  std::array<std::uint32_t, 2> address = {start, start};
  std::array<bool, 2> active{};
  for (std::size_t plane = 0; plane < 2; ++plane) {
    active[plane] = (display_control_[0] & 0x8000) != 0 && (display_control_[plane] & 0x0200) != 0;
  }
  for (int count = first_line() * kCommandsInLine; count > 0 && (active[0] || active[1]); --count) {
    active[1] = active[1] && picture_command(1, address[1]);
    active[0] = active[0] && picture_command(0, address[0]);
  }
}

// False when the list ends.
bool Mcd212::picture_command(std::size_t plane, std::uint32_t& address) {
  const std::uint32_t code = command(plane, address);
  address += 4;
  switch (code >> 28) {
  case 0x0:
    return false;
  case 0x2:
    set_line_list(plane, code & kListMask);
    return true;
  case 0x3:
    set_line_list(plane, code & kListMask);
    return false;
  case 0x4: // on at another place
    address = code & (kPlaneSize - 2);
    return true;
  case 0x5:
    set_video_start(plane, code);
    return false;
  default:
    common_command(plane, code);
    return true;
  }
}

void Mcd212::read_line_list(std::size_t plane) {
  constexpr std::uint32_t kListSize = 64;
  std::uint32_t address = line_list_[plane] & (kPlaneSize - 2);
  const std::uint32_t next = address + kListSize;
  line_list_[plane] = next;
  for (; address != next; address += 4) {
    const std::uint32_t code = command(plane, address);
    switch (code >> 28) {
    case 0x0:
      return;
    case 0x2:
      break;
    case 0x3:
      set_line_list(plane, code & kListMask);
      line_list_[plane] = code & (kPlaneSize - 4);
      return;
    case 0x4:
      set_video_start(plane, code);
      break;
    case 0x5:
      set_video_start(plane, code);
      return;
    default:
      common_command(plane, code);
      break;
    }
  }
}

// Those that mean the same in both lists.
void Mcd212::common_command(std::size_t plane, std::uint32_t code) {
  const unsigned number = code >> 24;
  if (number < 0x20) {
    return;
  }
  if (number < 0x70) {
    status_[1] |= static_cast<std::uint8_t>(4U >> plane);
  } else if ((number & 0xF8) == 0x78) {
    set_display(plane, code);
  } else {
    set_register(plane, number, code & 0xFFFFFF);
  }
}

void Mcd212::set_register(std::size_t plane, unsigned number, std::uint32_t value) {
  if (number >= 0x80 && number < 0xC0) {
    colors_[(color_bank_[plane] * 0x40 + number - 0x80) & 0xFF] = value & kColorMask;
    return;
  }
  if (number >= 0xD0 && number < 0xD8) {
    matte_[number & 7] = value;
    work_out_mattes();
    return;
  }
  if (number == 0xC3) {
    color_bank_[plane] = plane != 0 ? 2 | (value & 1) : value & 3;
    return;
  }
  if (plane != 0) {
    set_plane_register(1, number, value);
    return;
  }
  switch (number) { // that only the first list can set
  case 0xC0: {
    const bool again = ((coding_method_ ^ value) & kTwoMattes) != 0;
    coding_method_ = value;
    if (again) {
      work_out_mattes();
    }
    break;
  }
  case 0xC1:
    transparency_ = value;
    break;
  case 0xC2:
    plane_order_ = value & 7;
    break;
  case 0xCD:
    cursor_position_ = value;
    break;
  case 0xCE:
    cursor_control_ = value;
    break;
  case 0xCF:
    cursor_pattern_[value >> 16 & 0xF] = static_cast<std::uint16_t>(value);
    break;
  case 0xD8:
    backdrop_ = value & 0xF;
    break;
  default:
    set_plane_register(0, number, value);
    break;
  }
}

// Those that each plane has one of, which only its own list can set.
void Mcd212::set_plane_register(std::size_t plane, unsigned number, std::uint32_t value) {
  const auto second = static_cast<unsigned>(plane);
  if (number == 0xC4 + second * 2) {
    transparent_color_[plane] = value & kColorMask;
  } else if (number == 0xC7 + second * 2) {
    mask_color_[plane] = value & kColorMask;
  } else if (number == 0xCA + second) {
    dyuv_start_[plane] = value;
  } else if (number == 0xD9 + second) {
    mosaic_[plane] = value;
  } else if (number == 0xDB + second) {
    weight_[plane] = static_cast<std::uint8_t>(value & 0x3F);
    work_out_mattes();
  }
}

// Eight commands, or four for each of two mattes, that raise and lower the matte flags and change the weights at dots
// of the line. They are taken in their order, each when the line gets to its dot.
void Mcd212::work_out_mattes() {
  const bool two = (coding_method_ & kTwoMattes) != 0;
  std::array<bool, 2> flags{};
  std::array<std::uint8_t, 2> weights = weight_;
  std::array<std::size_t, 2> next = {0, 4};
  const std::array<std::size_t, 2> last = {two ? 4U : 8U, two ? 8U : 0U};
  for (std::size_t x = 0; x < static_cast<std::size_t>(kWidth); ++x) {
    for (std::size_t matte = 0; matte < 2; ++matte) {
      if (next[matte] >= last[matte] || x != (matte_[next[matte]] & 0x3FF)) {
        continue;
      }
      const std::uint32_t control = matte_[next[matte]];
      const unsigned what = control >> 20 & 0xF;
      ++next[matte];
      if (what == 0) {
        next[matte] = last[matte];
      }
      if (what == 4 || what == 6 || what >= 12) {
        weights[what >> 1 & 1] = static_cast<std::uint8_t>(control >> 10 & 0x3F);
      }
      if (what == 8 || what == 9 || what >= 12) {
        flags[two ? matte : control >> 16 & 1] = (what & 1) != 0;
      }
    }
    for (std::size_t plane = 0; plane < 2; ++plane) {
      weights_[plane][x] = weights[plane];
      matte_flags_[plane][x] = flags[plane];
    }
  }
}

// In steps of a sixtieth of a second, twelve of them for each of the times that can be set.
void Mcd212::blink() {
  constexpr unsigned kTimes = 60;
  const unsigned shown = cursor_control_ >> 19 & 7;
  const unsigned hidden = cursor_control_ >> 16 & 7;
  blink_time_ = static_cast<std::uint16_t>(blink_time_ + (is_ntsc() ? 5 : 6));
  if (!blinks_ && blink_time_ >= shown * kTimes) {
    blinks_ = true;
    blink_time_ = 0;
  }
  if (blinks_ && blink_time_ >= hidden * kTimes) {
    blinks_ = false;
    blink_time_ = 0;
  }
}

// ---- the planes ----

std::uint8_t Mcd212::color_index(std::size_t plane, unsigned value) const {
  const unsigned upper = plane != 0 ? 0x80 : 0;
  switch (coding(plane)) {
  case kClut8:
    return static_cast<std::uint8_t>(value);
  case kClut7:
    return static_cast<std::uint8_t>(upper | (value & 0x7F));
  case kClut77:
    return plane != 0 ? std::uint8_t{0}
                      : static_cast<std::uint8_t>(((coding_method_ & 0x400000) != 0 ? 0x80U : 0U) | (value & 0x7F));
  case kClut4:
    return static_cast<std::uint8_t>(upper | (value & 0x0F));
  default:
    return 0;
  }
}

// A plane is transparent always (0), by a colour (1), by the dot's own bit (2), by a matte (3, 4), by a matte or a
// colour (5, 6); 8 turns the condition round.
void Mcd212::decode(std::size_t plane) {
  const std::uint32_t address = video_start(plane);
  const unsigned kind = coding(plane);
  const unsigned condition = transparent_when(plane) & 7;
  const bool wanted = (transparent_when(plane) & 8) == 0;
  Flags& transparent = transparent_[plane];
  if (kind != 0 && condition >= 3 && condition <= 6) {
    const Flags& flags = matte_flags_[(condition & 1) != 0 ? 0 : 1];
    std::ranges::transform(flags, transparent.begin(), [wanted](bool flag) { return flag == wanted; });
  } else {
    transparent.fill(condition == 0 && wanted);
  }
  if (kind == 0 || address == 0) {
    plane_[plane].fill(kDark);
  } else if (kind == kDyuv) {
    decode_dyuv(plane, address);
  } else {
    decode_dots(plane, address);
  }
}

// Two bytes for each four dots: the steps of the brightness for two and two of them, and those of the two colour
// differences, which change halfway from one pair to the next.
void Mcd212::decode_dyuv(std::size_t plane, std::uint32_t address) {
  Colors& out = plane_[plane];
  const std::uint32_t start = dyuv_start_[plane];
  auto y = static_cast<std::uint8_t>(start >> 16);
  std::array<std::uint8_t, 2> pair = {byte(plane, address), byte(plane, address + 1)};
  auto u = static_cast<std::uint8_t>((start >> 8) + kDeltas[pair[0] >> 4]);
  auto v = static_cast<std::uint8_t>(start + kDeltas[pair[1] >> 4]);
  address += 2;
  const auto dots = static_cast<std::size_t>(width());
  for (std::size_t x = 0; x < dots; x += 4) {
    const auto middle = static_cast<std::uint8_t>(y + kDeltas[pair[0] & 0xF]);
    y = static_cast<std::uint8_t>(middle + kDeltas[pair[1] & 0xF]);
    std::uint8_t next_u = u;
    std::uint8_t next_v = v;
    if (x + 4 < dots) {
      pair = {byte(plane, address), byte(plane, address + 1)};
      address += 2;
      next_u = static_cast<std::uint8_t>(u + kDeltas[pair[0] >> 4]);
      next_v = static_cast<std::uint8_t>(v + kDeltas[pair[1] >> 4]);
    }
    out[x] = out[x + 1] = dyuv_color(middle, u, v);
    out[x + 2] = out[x + 3] = dyuv_color(y, (u + next_u) >> 1, (v + next_v) >> 1);
    u = next_u;
    v = next_v;
  }
  set_video_start(plane, address);
}

// A byte for each two dots, or two for the plane in 15 bits; as they are, each held for some dots, or with runs.
void Mcd212::decode_dots(std::size_t plane, std::uint32_t address) {
  const unsigned kind = coding(plane);
  const unsigned condition = transparent_when(plane) & 7;
  const bool wanted = (transparent_when(plane) & 8) == 0;
  const bool full_color = kind == kRgb555 && plane == 1;
  const bool by_color = !full_color && (condition == 1 || condition == 5 || condition == 6);
  const bool by_bit = full_color && condition == 2;
  const unsigned file = display_decoder_[plane] >> 8 & 3;
  const bool runs = file == 2;
  const std::size_t held = file == 3 ? std::size_t{4} << (display_decoder_[plane] >> 10 & 3) : 2;
  const std::uint32_t mask = ~mask_color_[plane] & kColorMask;
  const std::uint32_t key = transparent_color_[plane] & mask;
  const auto dots = static_cast<std::size_t>(width());
  Colors& out = plane_[plane];
  Flags& transparent = transparent_[plane];
  const std::size_t other_plane = plane ^ 1;
  std::uint32_t other = video_start(other_plane);

  for (std::size_t x = 0; x < dots;) {
    const unsigned value = byte(plane, address++);
    std::array<std::uint32_t, 2> color{};
    bool bit = false;
    if (full_color) {
      const unsigned word = static_cast<unsigned>(byte(other_plane, other++)) << 8 | value;
      color[0] = color[1] = (word >> 10 & 0x1F) << 19 | (word >> 5 & 0x1F) << 11 | (word & 0x1F) << 3;
      bit = by_bit && ((word & 0x8000) != 0) == wanted;
    } else if (kind == kClut4) {
      const unsigned digit = runs ? 7 : 15;
      color[0] = colors_[color_index(plane, value >> 4 & digit)];
      color[1] = colors_[color_index(plane, value & digit)];
    } else {
      color[0] = color[1] = colors_[color_index(plane, value)];
    }
    std::size_t end = x + held;
    if (runs) {
      const std::size_t count = (value & 0x80) != 0 ? byte(plane, address++) : 1;
      end = count != 0 ? x + count * 2 : dots; // none: to the line's end
    }
    end = std::min(end, dots);
    const std::array<bool, 2> hidden = {bit || (by_color && ((color[0] & mask) == key) == wanted),
                                        bit || (by_color && ((color[1] & mask) == key) == wanted)};
    for (; x < end; ++x) {
      out[x] = color[x & 1];
      transparent[x] = transparent[x] || hidden[x & 1];
    }
  }
  set_video_start(plane, address);
  if (full_color) {
    set_video_start(other_plane, other);
  }
}

// ---- the picture ----

void Mcd212::mix(std::span<std::uint32_t> out) const {
  const auto border = static_cast<std::size_t>(side_border());
  const auto dots = static_cast<std::size_t>(width());
  const bool external = (coding_method_ & 0x040000) != 0;
  const std::uint32_t backdrop = simple_color(external ? 0 : backdrop_);
  const bool one_only = (transparency_ & 0x800000) != 0; // the planes aren't mixed: the front one hides the other
  const std::size_t front = plane_order_ & 1;
  std::array<std::size_t, 2> hold{};
  for (std::size_t plane = 0; plane < 2; ++plane) {
    if ((mosaic_[plane] & 0x800000) != 0) {
      hold[plane] = (mosaic_[plane] & 0xFF) * (coding(plane) == kClut4 ? std::size_t{1} : std::size_t{2});
    }
  }
  std::ranges::fill(out.first(border), simple_color(0));
  std::ranges::fill(out.subspan(border + dots), simple_color(0));
  const auto plane_color = [&](std::size_t plane, std::size_t x) {
    return plane_[plane][hold[plane] != 0 ? x - x % hold[plane] : x];
  };
  // A dot is mostly as the one before it, as a colour is held for two dots or more.
  std::uint32_t last_first = 0, last_second = 0, last_mixed = 0;
  int last_weights = -1;
  for (std::size_t x = 0; x < dots; ++x) {
    std::uint32_t& dot = out[border + x];
    const bool no_first = transparent_[0][x], no_second = transparent_[1][x];
    if (no_first && no_second) {
      const std::uint32_t seen = external && border + x < outside_.size() ? outside_[border + x] : 0;
      dot = seen >> 24 != 0 ? seen : backdrop;
      continue;
    }
    const bool only_first = one_only && front == 0 && !no_first, only_second = one_only && front == 1 && !no_second;
    const std::uint32_t first = no_first || only_second ? kDark : plane_color(0, x);
    const std::uint32_t second = no_second || only_first ? kDark : plane_color(1, x);
    const int weights = weights_[0][x] << 8 | weights_[1][x];
    if (first != last_first || second != last_second || weights != last_weights) {
      last_first = first;
      last_second = second;
      last_weights = weights;
      const auto& first_levels = kWeighted[weights_[0][x]];
      const auto& second_levels = kWeighted[weights_[1][x]];
      const auto level = [&](unsigned shift) {
        const int sum = first_levels[first >> shift & 0xFF] + second_levels[second >> shift & 0xFF];
        return std::uint32_t{kFullRange[static_cast<std::size_t>(sum - kLeastSum)]} << shift;
      };
      last_mixed = kOpaque | level(16) | level(8) | level(0);
    }
    dot = last_mixed;
  }
}

void Mcd212::draw_cursor(int line, std::span<std::uint32_t> out) const {
  constexpr std::size_t kSide = 16;
  unsigned color = cursor_control_ & 0xF;
  if ((cursor_control_ & 0x800000) == 0) {
    return;
  }
  if (blinks_) {
    if ((cursor_control_ & 0x400000) == 0) {
      return;
    }
    color ^= 7; // it changes to the opposite colour
  }
  const int top = static_cast<int>(cursor_position_ >> 12 & 0x3FF) + first_line() + top_border();
  if (line < top || line >= top + static_cast<int>(kSide)) {
    return;
  }
  const unsigned pattern = cursor_pattern_[static_cast<std::size_t>(line - top)];
  const std::size_t wide = (cursor_control_ & 0x8000) != 0 ? 1 : 2;
  const auto left = (cursor_position_ & 0x3FF) + static_cast<std::size_t>(side_border());
  const auto end = static_cast<std::size_t>(width() + side_border());
  for (std::size_t dot = 0; dot < kSide * wide; ++dot) {
    if ((pattern << (dot / wide) & 0x8000) != 0 && left + dot < end) {
      out[left + dot] = simple_color(color);
    }
  }
}

void Mcd212::draw_line(int line) {
  const auto row = static_cast<std::size_t>(line - first_line()) * 2;
  const std::size_t field = (status_[0] & kField) != 0 ? 0 : 1;
  const std::span<std::uint32_t> all(picture_);
  const auto out = all.subspan((row + field) * kWidth, kWidth);
  if (in_picture(line)) {
    decode(0);
    decode(1);
    mix(out);
    draw_cursor(line, out);
  } else {
    std::ranges::fill(out, simple_color(0));
  }
  if (!interlaced()) {
    std::ranges::copy(out, all.subspan((row + (field ^ 1)) * kWidth, kWidth).begin());
  }
}

void Mcd212::begin_line(int line) {
  if (line == 0) {
    begin_picture();
  }
  if (line >= first_line()) {
    status_[0] |= 0x80;
    draw_line(line);
  }
  if (line == lines() - 1) {
    status_[0] ^= kField; // the other one, in a picture without them as well
  }
}

void Mcd212::end_line(int line) {
  if (!in_picture(line)) {
    return;
  }
  for (const std::size_t plane : {std::size_t{1}, std::size_t{0}}) {
    if ((display_control_[0] & 0x8000) != 0 && (display_control_[plane] & 0x0300) == 0x0300) {
      read_line_list(plane);
    }
  }
}

// ---- the memories' time ----

// The chip gives the processor five of each sixteen of its clocks while it reads for a picture itself.
int Mcd212::ram_wait(std::size_t plane, int line, int dot, std::int64_t clock) const {
  constexpr int kFree = 2;
  constexpr int kTurn = 11;
  const unsigned own = display_control_[plane];
  const bool past = dot >= kWidth;
  if ((display_control_[0] & 0x8000) == 0 || (own & 0x0200) == 0 || dot >= kLineClocks - 16 ||
      (past && (line < first_line() || (own & 0x0100) == 0))) {
    return kFree;
  }
  const int turn = static_cast<int>(clock * 2 & 15);
  return turn >= kTurn ? kFree : kFree + std::max((kTurn - turn) >> 1, 1);
}

int Mcd212::rom_wait() const {
  const int clocks = (control_[0] & 8) != 0 ? 4 + (control_[0] >> 8 & 3) * 2 : 12;
  return std::max(clocks / 2 - 4, 0);
}

void Mcd212::sync_state(emu::StateArchive& archive) {
  archive.section("mcd212", 1, [&] {
    archive.sync_array("status", std::span(status_));
    archive.sync_array("control", std::span(control_));
    archive.sync_array("display_control", std::span(display_control_));
    archive.sync_array("video_start", std::span(video_start_));
    archive.sync_array("display_decoder", std::span(display_decoder_));
    archive.sync_array("line_list_start", std::span(line_list_start_));
    archive.sync_array("line_list", std::span(line_list_));
    archive.sync_array("colors", std::span(colors_));
    archive.sync("coding_method", coding_method_);
    archive.sync("transparency", transparency_);
    archive.sync("plane_order", plane_order_);
    archive.sync_array("color_bank", std::span(color_bank_));
    archive.sync_array("transparent_color", std::span(transparent_color_));
    archive.sync_array("mask_color", std::span(mask_color_));
    archive.sync_array("dyuv_start", std::span(dyuv_start_));
    archive.sync("cursor_position", cursor_position_);
    archive.sync("cursor_control", cursor_control_);
    archive.sync_array("cursor_pattern", std::span(cursor_pattern_));
    archive.sync_array("matte", std::span(matte_));
    archive.sync("backdrop", backdrop_);
    archive.sync_array("mosaic", std::span(mosaic_));
    archive.sync_array("weight", std::span(weight_));
    archive.sync("blink_time", blink_time_);
    archive.sync("blinks", blinks_);
    if (interlaced()) { // the other field stays on the screen
      archive.sync_array("picture", std::span(picture_));
    }
    if (archive.is_reading()) {
      backdrop_ &= 0xF;
      work_out_mattes();
    }
  });
}

} // namespace vitrine::devices
