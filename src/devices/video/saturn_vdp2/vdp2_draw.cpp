// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/vdp/{vdp.cpp,renderer/vdp_renderer_sw.cpp},
// include/ymir/hw/vdp/{vdp2_regs.hpp,vdp2_defs.hpp,vdp_state.hpp}
// Modifications: Copyright (C) 2026 Vitrine contributors

// The VDP2's picture, a line at a time: which memory each plane may read, what each has in the line, and all of them
// over each other.

#include "devices/video/saturn_vdp2/vdp2_picture.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>

namespace vitrine::devices {

namespace {

constexpr std::uint32_t kNothing = 0xFFFFFFFF;

// `count` bits of `value` from `from` on, with their sign.
[[nodiscard]] constexpr std::int32_t signed_bits(std::uint32_t value, unsigned from, unsigned count) {
  return static_cast<std::int32_t>(value << (32 - from - count)) >> (32 - count);
}

// Red is in the low byte, then green and blue.
[[nodiscard]] constexpr std::uint32_t widened(std::uint16_t colour) {
  return static_cast<std::uint32_t>(colour & 0x8000) << 16 | static_cast<std::uint32_t>(colour & 0x7C00) << 9 |
         static_cast<std::uint32_t>(colour & 0x03E0) << 6 | static_cast<std::uint32_t>(colour & 0x001F) << 3;
}

[[nodiscard]] constexpr std::uint32_t averaged(std::uint32_t one, std::uint32_t other) {
  return (one & other) + ((one ^ other) >> 1 & 0x7F7F7F7F);
}

template <class Mix>
[[nodiscard]] std::uint32_t mixed(std::uint32_t top, std::uint32_t below, Mix&& mix) {
  std::uint32_t result = 0;
  for (const unsigned part : {0U, 8U, 16U})
    result |= static_cast<std::uint32_t>(
                  std::clamp(mix(static_cast<int>(top >> part & 0xFF), static_cast<int>(below >> part & 0xFF)), 0, 255))
              << part;
  return result;
}

// Eight dots at a time, a byte each, whose top bit stays clear.
constexpr std::uint64_t kOnes = 0x0101010101010101U;
constexpr std::uint64_t kTops = kOnes << 7;

std::uint64_t eight_at(const void* from) {
  std::uint64_t value = 0;
  std::memcpy(&value, from, sizeof value);
  return value;
}

// FF where the byte isn't 0, for bytes up to 7F.
constexpr std::uint64_t where_set(std::uint64_t bytes) {
  const std::uint64_t set = (bytes + (kTops - kOnes)) >> 7 & kOnes;
  return (set << 8) - set;
}

// The higher byte of each pair stays in `one`, the lower one goes to `other`.
constexpr void sort_bytes(std::uint64_t& one, std::uint64_t& other) {
  const std::uint64_t higher = ((one | kTops) - other) >> 7 & kOnes, mask = (higher << 8) - higher;
  const std::uint64_t swapped = (one ^ other) & ~mask;
  one ^= swapped;
  other ^= swapped;
}

// Puts each key in its place among the three highest so far.
void put_in_order(std::uint8_t* first, std::uint8_t* second, std::uint8_t* third, std::uint64_t keys) {
  std::uint64_t one = eight_at(first), two = eight_at(second), three = eight_at(third);
  sort_bytes(one, keys);
  sort_bytes(two, keys);
  sort_bytes(three, keys);
  std::memcpy(first, &one, sizeof one);
  std::memcpy(second, &two, sizeof two);
  std::memcpy(third, &three, sizeof three);
}

// What the data in the frame buffer say with each of the sixteen types of sprite.
struct SpriteType {
  std::uint8_t colour, ratio, ratio_bits, priority, priority_bits;
  bool shade;
  std::uint8_t pattern; // how many bits are compared with those of a shadow
};
constexpr std::array<SpriteType, 16> kSpriteTypes{{{11, 11, 3, 14, 2, false, 11},
                                                   {11, 11, 2, 13, 3, false, 11},
                                                   {11, 11, 3, 14, 1, true, 11},
                                                   {11, 11, 2, 13, 2, true, 11},
                                                   {10, 10, 3, 13, 2, true, 10},
                                                   {11, 11, 1, 12, 3, true, 11},
                                                   {10, 10, 2, 12, 3, true, 10},
                                                   {9, 9, 3, 12, 3, true, 9},
                                                   {7, 0, 0, 7, 1, false, 7},
                                                   {6, 6, 1, 7, 1, false, 6},
                                                   {6, 0, 0, 6, 2, false, 6},
                                                   {6, 6, 2, 0, 0, false, 6},
                                                   {8, 0, 0, 7, 1, false, 8},
                                                   {8, 6, 1, 7, 1, false, 8},
                                                   {8, 0, 0, 6, 2, false, 8},
                                                   {8, 6, 2, 0, 0, false, 8}}};

// The bit of a register that has one for each plane: the turned plane's comes after those of the scrolled ones.
[[nodiscard]] constexpr unsigned place_of(unsigned plane) { return plane == 0 ? 4 : plane - 1; }

} // namespace

// ---- what it is told ----

SaturnVdp2Picture::SaturnVdp2Picture(const SaturnVdp1& vdp1, std::span<const std::uint8_t> memory,
                                     std::span<const std::uint8_t> colours, std::span<const std::uint16_t> registers)
    : vdp1_(vdp1), true_memory_(memory), true_colours_(colours), true_registers_(registers), memory_(memory.data()),
      colours_(colours.data()), registers_(registers.data()) {}

void SaturnVdp2Picture::keep_copies(bool own) {
  copies_ = own;
  own_memory_.resize(own ? kMemory : 0);
  own_memory_.shrink_to_fit();
  memory_ = own ? own_memory_.data() : true_memory_.data();
  colours_ = own ? own_colours_.data() : true_colours_.data();
  registers_ = own ? own_registers_.data() : true_registers_.data();
  take_all();
}

void SaturnVdp2Picture::take_all() {
  if (copies_) {
    std::ranges::copy(true_memory_, own_memory_.begin());
    std::ranges::copy(true_colours_, own_colours_.begin());
    std::ranges::copy(true_registers_, own_registers_.begin());
  }
  colours_stale_ = accesses_stale_ = true;
}

void SaturnVdp2Picture::reset() {
  scrolled_ = {};
  turned_ = {};
  fetches_ = {};
}

void SaturnVdp2Picture::clear() { std::fill(pixels_.begin(), pixels_.end(), 0xFF000000U); }

void SaturnVdp2Picture::set_size(int dots, int lines, bool clears) {
  if (clears && (dots != dots_ || lines != lines_))
    clear();
  dots_ = dots;
  lines_ = lines;
}

void SaturnVdp2Picture::execute(const Order& order) {
  switch (order.kind) {
  case Order::Kind::Memory:
    if (copies_) {
      own_memory_[order.at] = static_cast<std::uint8_t>(order.value >> 8);
      own_memory_[order.at + 1] = static_cast<std::uint8_t>(order.value);
    }
    break;
  case Order::Kind::Colour:
    if (copies_) {
      own_colours_[order.at] = static_cast<std::uint8_t>(order.value >> 8);
      own_colours_[order.at + 1] = static_cast<std::uint8_t>(order.value);
    }
    ready_colour(order.at);
    break;
  case Order::Kind::Register: {
    if (copies_)
      own_registers_[order.at] = order.value;
    const std::uint32_t offset = order.at * 2;
    if (offset <= 0x2A || offset == 0x98 || offset == 0x9A)
      accesses_stale_ = true;
    colours_stale_ = colours_stale_ || order.flags != 0;
    break;
  }
  case Order::Kind::Colours:
    colours_stale_ = true;
    break;
  case Order::Kind::Begin:
    begin_picture(order.flags != 0);
    break;
  case Order::Kind::Line:
    y_ = static_cast<int>(order.at);
    odd_ = (order.value & kOdd) != 0;
    shown_ = (order.value & kShown) != 0;
    back_border_ = (order.value & kBackBorder) != 0;
    monitor_ = (order.value & kMonitor) != 0;
    sprites_ = {vdp1_.frame((order.value & kSecond) != 0 ? 1 : 0), (order.value & kBytes) != 0,
                (order.value & kRotated) != 0, (order.value & kHdtv) != 0};
    draw_line();
    break;
  }
}

// With colours of 24 bits, the two halves of each lie in different halves of the memory.
void SaturnVdp2Picture::ready_colour(std::size_t place) {
  if (colour_mode() < 2) {
    ready_colours_[place / 2] = widened(colour_word(place));
  } else {
    const std::size_t low = place & 0x7FE;
    ready_colours_[low / 2] = ready_colours_[low / 2 + 0x400] =
        static_cast<std::uint32_t>(colour_word(low)) << 16 | colour_word(low + 0x800);
  }
}

void SaturnVdp2Picture::make_colours() {
  colours_stale_ = false;
  for (std::size_t place = 0; place < (colour_mode() < 2 ? kColours : kColours / 2); place += 2)
    ready_colour(place);
}

void SaturnVdp2Picture::begin_picture(bool lower) {
  for (unsigned plane = 0; plane < 4; ++plane) {
    Scrolled& scrolled = scrolled_[plane];
    scrolled.x = 0;
    scrolled.y = !lower ? 0 : plane < 2 ? bits(0x7C + plane * 16, 0, 3) << 8 | bits(0x7E + plane * 16, 8, 8) : 0x100;
    scrolled.mosaic_line = 0;
    if (plane < 2)
      scrolled.table = table_address(0xA0 + plane * 4) & ~3U;
  }
}

void SaturnVdp2Picture::sync_state(emu::StateArchive& archive) {
  for (Scrolled& scrolled : scrolled_) {
    archive.sync("scrolled x", scrolled.x);
    archive.sync("scrolled y", scrolled.y);
    archive.sync("scrolled step", scrolled.step);
    archive.sync("scrolled table", scrolled.table);
    archive.sync("cell scroll", scrolled.cell_scroll);
    archive.sync("mosaic line", scrolled.mosaic_line);
  }
  for (Turned& turned : turned_) {
    archive.sync("turned x", turned.x);
    archive.sync("turned y", turned.y);
    archive.sync("coefficient", turned.coefficient);
  }
  for (Fetch& fetch : fetches_) {
    archive.sync("current pattern", fetch.current);
    archive.sync("next pattern", fetch.next);
  }
  if (archive.is_reading()) {
    for (Fetch& fetch : fetches_)
      fetch.index = fetch.cell = fetch.address = kNothing;
  }
}

// ---- who may read the memory when ----

// Each bank of memory gives its eight accesses in the time of eight dots (four in a picture of 640 or 704) to those
// that the registers name. A plane without enough of them has nothing, and one whose accesses come in a bad order has
// it late.
void SaturnVdp2Picture::find_accesses() {
  accesses_stale_ = false;
  const auto access = [&](unsigned bank, unsigned slot) {
    return static_cast<unsigned>(reg(0x10 + bank * 4 + (slot >> 2) * 2)) >> (12 - (slot & 3) * 4) & 15;
  };
  const bool high = bits(0x00, 1, 2) != 0, split_a = bit(0x0E, 8), split_b = bit(0x0E, 9);
  const unsigned slots = high ? 4 : 8;
  const auto whole = [&](unsigned bank) { return (bank == 1 && !split_a) || (bank == 3 && !split_b); };
  const auto bitmap = [&](unsigned plane) { return plane < 2 && bit(0x28, plane * 8 + 1); };
  const auto big = [&](unsigned plane) { return plane < 2 ? bit(0x28, plane * 8) : bit(0x2A, (plane - 2) * 4); };

  for (unsigned plane = 0; plane < kPlanes; ++plane) {
    late_[plane].fill(false);
    ahead_[plane].fill(0);
    names_[plane].fill(false);
    dots_read_[plane].fill(false);
  }
  std::array<unsigned, 4> names{}, dots{};
  std::array<std::array<unsigned, 4>, 4> names_of{}, dots_of{};
  std::array<int, 4> first{-1, -1, -1, -1};
  std::array<unsigned, 4> first_half{};
  std::array<std::array<bool, 4>, 4> found{};
  for (unsigned slot = 0; slot < slots; ++slot) {
    for (unsigned bank = 0; bank < 4; ++bank) {
      const unsigned who = access(bank, slot), plane = who & 3;
      if (whole(bank) || who >= 8)
        continue;
      if (who < 4) {
        names[plane] |= 1U << slot;
        names_of[plane][bank] |= 1U << slot;
        continue;
      }
      dots[plane] |= 1U << slot;
      dots_of[plane][bank] |= 1U << slot;
      if (!bitmap(plane) || !high)
        continue;
      if (first[plane] < 0) {
        first[plane] = static_cast<int>(slot);
        first_half[plane] = bank >> 1;
      } else if (!found[plane][bank] && static_cast<int>(slot) > first[plane] && bank >> 1 != first_half[plane]) {
        ahead_[plane + 1][bank] = 8;
      }
      found[plane][bank] = true;
    }
  }

  const bool turned = bit(0x20, 4), both_turned = bit(0x20, 5);
  const unsigned first_scrolled = both_turned ? 1 : 0;
  std::array<unsigned, 4> needed{};
  constexpr std::array<unsigned, 8> kNeeded{1, 2, 4, 4, 8, 8, 8, 8};
  needed[0] = kNeeded[bits(0x28, 4, 3)];
  needed[1] = kNeeded[bits(0x28, 12, 2)];
  needed[2] = kNeeded[bits(0x2A, 1, 1)];
  needed[3] = kNeeded[bits(0x2A, 5, 1)];

  for (unsigned plane = first_scrolled; plane < 4; ++plane) {
    if (bitmap(plane) || names[plane] == 0 || dots[plane] == 0 || (plane < 2 && (names[plane] & 1) != 0))
      continue;
    const auto name = static_cast<unsigned>(std::countr_zero(names[plane]));
    std::array<bool, 4>& late = late_[plane + 1];
    if (high) {
      constexpr std::array<std::array<unsigned, 4>, 2> kGood{{{0x7, 0xE, 0xD, 0xB}, {0x7, 0xE, 0xC, 0x8}}};
      if (name < 4 && (dots[plane] < names[plane] || (dots[plane] & kGood[big(plane) ? 1 : 0][name]) == 0))
        late.fill(true);
      continue;
    }
    constexpr std::array<unsigned, 8> kGood{0xF7, 0xEF, 0xCF, 0x8F, 0x0F, 0x0E, 0x0C, 0x08};
    const bool enough = static_cast<unsigned>(std::popcount(dots[plane] & kGood[name])) >= needed[plane];
    for (unsigned bank = 0; bank < 4; ++bank) {
      const unsigned here = dots_of[plane][bank], name_here = names_of[plane][bank];
      if (here == 0 || (here & kGood[name]) != 0 || (enough && name_here == 0))
        continue;
      if ((here & ~kGood[name]) >= 0x10) {
        if (!big(plane))
          late.fill(true);
      } else if (static_cast<int>(name) < std::countr_zero(dots[plane])) {
        if (name_here == 0 || (here & kGood[static_cast<unsigned>(std::countr_zero(name_here))]) == 0)
          ahead_[plane + 1].fill(8);
      } else {
        late.fill(true);
      }
    }
  }

  for (unsigned bank = 0; bank < 4; ++bank) {
    const unsigned turned_use = bits(0x0E, bank * 2, 2); // 1 coefficients, 2 patterns, 3 dots
    if (turned && (!both_turned || bank < 2)) {
      names_[0][bank] = turned_use == 2;
      dots_read_[0][bank] = turned_use == 3;
    }
    if (both_turned) {
      names_[1][bank] = bank == 3;
      dots_read_[1][bank] = bank == 2;
    }
    for (unsigned plane = first_scrolled; plane < 4; ++plane) {
      if (!bit(0x20, plane) || (both_turned && bank >= 2) || (turned && turned_use != 0) || needed[plane] > slots ||
          static_cast<unsigned>(std::popcount(dots[plane])) < needed[plane])
        continue;
      for (unsigned slot = 0; slot < slots; ++slot) {
        names_[plane + 1][bank] = names_[plane + 1][bank] || access(bank, slot) == plane;
        dots_read_[plane + 1][bank] = dots_read_[plane + 1][bank] || access(bank, slot) == plane + 4;
      }
    }
  }
  for (unsigned plane = 0; plane < kPlanes; ++plane) {
    for (const unsigned bank : {1U, 3U}) {
      if (!whole(bank))
        continue;
      names_[plane][bank] = names_[plane][bank - 1];
      dots_read_[plane][bank] = dots_read_[plane][bank - 1];
      ahead_[plane][bank] = ahead_[plane][bank - 1];
    }
  }
  find_cell_scroll();
}

// The table of each column's scrolling is shared by two planes. What is read late counts for the next column.
void SaturnVdp2Picture::find_cell_scroll() {
  cell_scroll_step_ = 0;
  cell_scroll_first_ = {};
  cell_scroll_late_ = cell_scroll_twice_ = {};
  for (unsigned slot = 0; slot < 8; ++slot) {
    for (unsigned plane = 0; plane < 2; ++plane) {
      bool read = false;
      for (unsigned bank = 0; bank < 4; ++bank)
        read = read ||
               (reg(0x10 + bank * 4 + (slot >> 2) * 2) >> (12 - (slot & 3) * 4) & 15) == static_cast<int>(12 + plane);
      if (!read || !bit(0x9A, plane * 8))
        continue;
      cell_scroll_first_[plane] = cell_scroll_step_;
      cell_scroll_step_ += 4;
      cell_scroll_late_[plane] = slot >= 3;
      cell_scroll_twice_[plane] = plane == 0 && slot >= 2;
    }
  }
}

// ---- the planes, as the registers have them ----

bool SaturnVdp2Picture::plane_on(unsigned plane) const {
  const bool turned = bit(0x20, 4), both = turned && bit(0x20, 5);
  if (plane == 0)
    return turned;
  if (both)
    return plane == 1;
  // Planes of many colours take the accesses of others.
  const unsigned first = bits(0x28, 4, 3), second = bits(0x28, 12, 2);
  switch (plane) {
  case 1:
    return bit(0x20, 0) || bit(0x20, 5);
  case 2:
    return bit(0x20, 1) && first != 4;
  case 3:
    return bit(0x20, 2) && first < 2;
  default:
    return bit(0x20, 3) && first != 4 && second < 2;
  }
}

void SaturnVdp2Picture::read_planes() {
  constexpr std::array<std::uint32_t, 16> kMasks{0x7F,  0x7E,  0x7E,  0x7C,  0x3F, 0x3E, 0x3E, 0x3C,
                                                 0x1FF, 0x1FE, 0x1FE, 0x1FC, 0xFF, 0xFE, 0xFE, 0xFC};
  constexpr std::array<unsigned, 4> kPage{13, 14, 11, 12};
  const auto page = [&](const Plane& plane, unsigned size, unsigned map) {
    const unsigned kind = (plane.big_cells ? 2 : 0) | (plane.two_words ? 1 : 0);
    return (map & kMasks[kind * 4 + size]) << kPage[kind];
  };
  for (unsigned index = 0; index < kPlanes; ++index) {
    Plane& plane = planes_[index];
    plane.on = plane_on(index);
    if (!plane.on)
      continue;
    const unsigned at = place_of(index), scrolled = index - 1;
    const unsigned control = index == 0 ? 0x2A : index < 3 ? 0x28 : 0x2A;
    const unsigned shift = index == 0 ? 8 : index < 3 ? scrolled * 8 : (index - 3) * 4;
    plane.big_cells = bit(control, shift);
    plane.bitmap = index < 3 && bit(control, shift + 1);
    const unsigned size = index == 0 ? bits(control, 10, 1) : index < 3 ? bits(control, shift + 2, 2) : 0;
    plane.width = size >= 2 ? 1024 : 512;
    plane.height = (size & 1) != 0 ? 512 : 256;
    const unsigned format = index == 0   ? bits(control, 12, 3)
                            : index == 1 ? bits(control, 4, 3)
                            : index == 2 ? bits(control, 12, 2)
                                         : bits(control, shift + 1, 1);
    plane.format = static_cast<Format>(std::min(format, 4U));
    const std::uint16_t supplement = reg(index == 0 ? 0x38 : 0x30 + scrolled * 2);
    plane.supplement = supplement;
    plane.two_words = (supplement & 0x8000) == 0;
    plane.extended = (supplement & 0x4000) != 0;
    const unsigned bitmap_register = index == 0 ? 0x2E : 0x2C, bitmap_shift = index == 2 ? 8 : 0;
    plane.bitmap_palette = bits(bitmap_register, bitmap_shift, 3) << 8;
    plane.bitmap_calculates = bit(bitmap_register, bitmap_shift + 4);
    plane.bitmap_priority = bit(bitmap_register, bitmap_shift + 5);
    plane.clear = !bit(0x20, 8 + at);
    plane.mosaic = bit(0x22, at);
    plane.codes = static_cast<std::uint8_t>(bit(0x24, at) ? reg(0x26) >> 8 : reg(0x26) & 0xFF);
    plane.line_colour = bit(0xE8, at);
    plane.shadowed = bit(0xE2, at);
    plane.calculates = bit(0xEC, at);
    plane.priority_mode = static_cast<std::uint8_t>(bits(0xEA, at * 2, 2));
    plane.calculation_mode = static_cast<std::uint8_t>(bits(0xEE, at * 2, 2));
    const unsigned pair = index == 0 ? 4 : scrolled >> 1 << 1, half = index == 0 ? 0 : (scrolled & 1) * 8;
    plane.priority = static_cast<std::uint8_t>(bits(0xF8 + pair, half, 3));
    plane.ratio = static_cast<std::uint8_t>(bits(0x108 + pair, half, 5) ^ 31);
    plane.colours = index == 0 ? bits(0xE6, 0, 3) << 8 : bits(0xE4, scrolled * 4, 3) << 8;
    const unsigned windows = index == 0 ? 0xD4 : 0xD0 + (scrolled >> 1) * 2;
    plane.windows = {static_cast<std::uint8_t>(bits(windows, half, 8)), true};
    plane.reads_names = names_[index];
    plane.reads_dots = dots_read_[index];
    plane.late = late_[index];
    plane.ahead = ahead_[index];
    if (index > 0) {
      for (unsigned map = 0; map < 4; ++map)
        pages_[scrolled][map] =
            page(plane, bits(0x3A, scrolled * 2, 2),
                 bits(0x3C, scrolled * 4, 3) << 6 | bits(0x40 + scrolled * 4 + (map >> 1) * 2, (map & 1) * 8, 6));
    }
    if (index < 2) {
      for (unsigned by = 0; by < 2; ++by)
        for (unsigned map = 0; map < 16; ++map)
          turned_pages_[by][index][map] =
              page(plane, bits(0x3A, 8 + by * 4, 2),
                   bits(0x3E, by * 4, 3) << 6 | bits(0x50 + by * 16 + (map >> 1) * 2, (map & 1) * 8, 6));
    }
  }
}

// ---- how the planes lie in the line ----

void SaturnVdp2Picture::scroll_line(unsigned plane) {
  Scrolled& scrolled = scrolled_[plane];
  if (plane >= 2) {
    scrolled.step = 0x100;
    return;
  }
  const unsigned at = plane * 8;
  scrolled.step = bits(0x78 + plane * 16, 0, 3) << 8 | bits(0x7A + plane * 16, 8, 8);
  if ((static_cast<unsigned>(y_) & ((1U << bits(0x9A, at + 4, 2)) - 1)) != 0)
    return;
  const auto next = [&](unsigned count) {
    const std::uint32_t value = long_word(scrolled.table) >> 8 & ((1U << count) - 1);
    scrolled.table += 4;
    return value;
  };
  const int times = double_density() && (y_ > 0 || odd_) ? 2 : 1;
  for (int time = 0; time < times; ++time) {
    if (bit(0x9A, at + 1))
      scrolled.x = next(19);
    if (bit(0x9A, at + 2))
      scrolled.y = next(19);
    if (bit(0x9A, at + 3))
      scrolled.step = next(11);
  }
}

bool SaturnVdp2Picture::has_coefficient(unsigned which, std::uint32_t at) const {
  if (bit(0x0E, 15)) // they are among the colours
    return true;
  const std::uint32_t address = (at >> 10) * 4 >> (bit(0xB4, which * 8 + 1) ? 1 : 0);
  unsigned bank = address >> 17 & 3;
  if ((bank == 1 && !bit(0x0E, 8)) || (bank == 3 && !bit(0x0E, 9)))
    --bank;
  return bits(0x0E, bank * 2, 2) == 1;
}

template <bool kColours, bool kWords, bool kCentre>
SaturnVdp2Picture::Coefficient SaturnVdp2Picture::coefficient(std::uint32_t at) const {
  const std::uint32_t offset = at >> 10;
  if constexpr (kWords) {
    const std::uint16_t data = kColours ? read_colour(offset * 2 | 0x800) : word(offset * 2);
    return {signed_bits(data, 0, 15) * (kCentre ? 1 << 14 : 1 << 6), 0, (data & 0x8000) != 0};
  }
  const std::uint32_t place = offset * 4 | 0x800;
  const std::uint32_t data =
      kColours ? static_cast<std::uint32_t>(read_colour(place)) << 16 | read_colour(place + 2) : long_word(offset * 4);
  const auto value = static_cast<std::uint32_t>(signed_bits(data, 0, 24)) << (kCentre ? 8 : 0);
  return {static_cast<std::int32_t>(value), static_cast<std::uint8_t>(data >> 24 & 0x7F), data >> 31 != 0};
}

SaturnVdp2Picture::ReadCoefficient SaturnVdp2Picture::coefficient_reader(unsigned which) const {
  static constexpr std::array<ReadCoefficient, 8> kReaders{
      &SaturnVdp2Picture::coefficient<false, false, false>, &SaturnVdp2Picture::coefficient<false, false, true>,
      &SaturnVdp2Picture::coefficient<false, true, false>,  &SaturnVdp2Picture::coefficient<false, true, true>,
      &SaturnVdp2Picture::coefficient<true, false, false>,  &SaturnVdp2Picture::coefficient<true, false, true>,
      &SaturnVdp2Picture::coefficient<true, true, false>,   &SaturnVdp2Picture::coefficient<true, true, true>};
  const bool colours = bit(0x0E, 15), words = bit(0xB4, which * 8 + 1), centre = bits(0xB4, which * 8 + 2, 2) == 3;
  return kReaders[(colours ? 4U : 0U) | (words ? 2U : 0U) | (centre ? 1U : 0U)];
}

// Where each dot of the line lies on a turned plane, by the two tables of parameters.
void SaturnVdp2Picture::turn_line() {
  const std::uint32_t base = table_address(0xBC) & 0xFFF7C;
  const int dots = wide() ? dots_ / 2 : dots_;
  bool by_dot = bit(0x0E, 15);
  for (unsigned bank = 0; bank < 4; ++bank)
    by_dot = by_dot || (bits(0x0E, bank * 2, 2) == 1 && ((bank & 1) == 0 || bit(0x0E, 8 + (bank >> 1))));
  const std::uint32_t line_colours =
      word(table_address(0xA8) + (bit(0xA8, 15) ? static_cast<std::uint32_t>(y_) * 2 : 0)) & 0x780U;

  for (unsigned which = 0; which < 2; ++which) {
    const auto table = [&](std::uint32_t offset) { return long_word(base + which * 0x80 + offset); };
    const auto place = [&](std::uint32_t offset) { return signed_bits(word(base + which * 0x80 + offset), 0, 14); };
    Turned& turned = turned_[which];
    TurnedLine& line = turned_lines_[which];
    const unsigned again = which * 8;
    const auto starts = [&](unsigned what) {
      return y_ == 0 || bit(0xB2, again + what); // the chip clears these bits: see SaturnVdp2::order_line
    };
    const std::int32_t start_x = signed_bits(table(0x00), 6, 23), start_y = signed_bits(table(0x04), 6, 23);
    const std::int32_t start_z = signed_bits(table(0x08), 6, 23);
    const std::int32_t down_x = signed_bits(table(0x0C), 6, 13), down_y = signed_bits(table(0x10), 6, 13);
    const std::int32_t across_x = signed_bits(table(0x14), 6, 13), across_y = signed_bits(table(0x18), 6, 13);
    turned.x = starts(0) ? start_x : turned.x + down_x;
    turned.y = starts(1) ? start_y : turned.y + down_y;
    turned.coefficient = starts(2) ? (bits(0xB6, which * 8, 3) << 26) + (table(0x54) >> 6)
                                   : turned.coefficient + static_cast<std::uint32_t>(signed_bits(table(0x58), 6, 20));

    std::array<std::int64_t, 6> matrix{};
    for (unsigned at = 0; at < 6; ++at)
      matrix[at] = signed_bits(table(0x1C + at * 4), 6, 14);
    const std::int64_t view_x = place(0x34), view_y = place(0x36), view_z = place(0x38);
    const std::int64_t centre_x = place(0x3C), centre_y = place(0x3E), centre_z = place(0x40);
    const std::int64_t from_x = turned.x - view_x * 1024, from_y = turned.y - view_y * 1024,
                       from_z = start_z - view_z * 1024;
    const auto product = [&](unsigned row, std::int64_t x, std::int64_t y, std::int64_t z) {
      return matrix[row] * x + matrix[row + 1] * y + matrix[row + 2] * z;
    };
    auto x = static_cast<std::int32_t>(product(0, from_x, from_y, from_z) >> 10);
    auto y = static_cast<std::int32_t>(product(3, from_x, from_y, from_z) >> 10);
    auto shift_x = static_cast<std::int32_t>(product(0, view_x - centre_x, view_y - centre_y, view_z - centre_z) +
                                             centre_x * 1024 + signed_bits(table(0x44), 6, 24));
    const auto shift_y = static_cast<std::int32_t>(product(3, view_x - centre_x, view_y - centre_y, view_z - centre_z) +
                                                   centre_y * 1024 + signed_bits(table(0x48), 6, 24));
    const auto step_x = static_cast<std::int32_t>(product(0, across_x, across_y, 0) >> 10);
    const auto step_y = static_cast<std::int32_t>(product(3, across_x, across_y, 0) >> 10);
    std::int64_t scale_x = signed_bits(table(0x4C), 0, 24), scale_y = signed_bits(table(0x50), 0, 24);

    const bool uses = bit(0xB4, which * 8), coloured = bit(0xB4, which * 8 + 4);
    const unsigned what = bits(0xB4, which * 8 + 2, 2);
    std::uint32_t at = turned.coefficient;
    const auto along = static_cast<std::uint32_t>(signed_bits(table(0x5C), 6, 20));
    Coefficient factor{0, 0, true};
    const ReadCoefficient read = coefficient_reader(which);
    std::array<bool, 4> readable{}; // by bank
    const unsigned halved = bit(0xB4, which * 8 + 1) ? 1 : 0;
    for (std::uint32_t bank = 0; bank < readable.size(); ++bank)
      readable[bank] = has_coefficient(which, bank << (25 + halved));
    if (uses && (!by_dot || has_coefficient(which, at)))
      factor = (this->*read)(at);
    if (!uses || !by_dot) { // one for the whole line
      if (uses) {
        if (what == 0 || what == 1)
          scale_x = factor.value;
        if (what == 0 || what == 2)
          scale_y = factor.value;
        if (what == 3)
          shift_x = static_cast<std::int32_t>(static_cast<std::uint32_t>(factor.value) << 2);
        std::fill_n(line.clear.begin(), dots, factor.clear);
        if (coloured)
          std::fill_n(line.line_colour.begin(), dots, colour_at(line_colours | factor.line_colour));
      }
      for (std::size_t to = 0; to < static_cast<std::size_t>(dots); ++to) {
        line.x[to] = static_cast<std::int32_t>((scale_x * x >> 16) + shift_x) >> 10;
        line.y[to] = static_cast<std::int32_t>((scale_y * y >> 16) + shift_y) >> 10;
        x += step_x;
        y += step_y;
      }
    }
    for (std::size_t to = 0; uses && by_dot && to < static_cast<std::size_t>(dots); ++to) {
      if (what == 0 || what == 1)
        scale_x = factor.value;
      if (what == 0 || what == 2)
        scale_y = factor.value;
      if (what == 3)
        shift_x = static_cast<std::int32_t>(static_cast<std::uint32_t>(factor.value) << 2);
      line.clear[to] = factor.clear;
      if (coloured)
        line.line_colour[to] = colour_at(line_colours | factor.line_colour);
      line.x[to] = static_cast<std::int32_t>((scale_x * x >> 16) + shift_x) >> 10;
      line.y[to] = static_cast<std::int32_t>((scale_y * y >> 16) + shift_y) >> 10;
      x += step_x;
      y += step_y;
      const std::uint32_t last = std::exchange(at, at + along);
      if (at >> 10 != last >> 10 && readable[at >> (25 + halved) & 3])
        factor = (this->*read)(at);
    }
    if (which == 0 && sprites_.rotated()) {
      std::int32_t sprite_x = start_x + y_ * down_x, sprite_y = start_y + y_ * down_y;
      for (std::size_t dot = 0; dot < static_cast<std::size_t>(dots); ++dot) {
        line.sprite_x[dot] = sprite_x >> 10;
        line.sprite_y[dot] = sprite_y >> 10;
        sprite_x += across_x;
        sprite_y += across_y;
      }
    }
  }
}

// ---- windows ----

// Which dots of the line are in what the two windows, and that of the sprites, leave out.
void SaturnVdp2Picture::window(Windows windows, Row<bool>& inside) const {
  const auto end = inside.begin() + dots_;
  if ((windows.bits & (windows.sprites ? 0x2A : 0x0A)) == 0) {
    std::fill(inside.begin(), end, false);
    return;
  }
  const bool any = (windows.bits & 0x80) == 0; // or else all of them
  std::fill(inside.begin(), end, !any);
  const int line = interlaced() && !monitor_ ? y_ * 2 + (odd_ ? 1 : 0) : y_;
  const int twice = bits(0x00, 6, 2) == 2 ? 2 : 1;
  for (unsigned index = 0; index < 2; ++index) {
    if ((windows.bits >> (index * 2 + 1) & 1) == 0)
      continue;
    const bool outside = (windows.bits >> (index * 2) & 1) != 0;
    const unsigned at = 0xC0 + index * 8;
    const int top = static_cast<std::int16_t>(reg(at + 2)) * twice,
              bottom = static_cast<std::int16_t>(reg(at + 6)) * twice;
    if (line < top || line > bottom) {
      if (any == outside) {
        std::fill(inside.begin(), end, any);
        return;
      }
      continue;
    }
    int left = static_cast<std::int16_t>(reg(at)), right = static_cast<std::int16_t>(reg(at + 4));
    if (bit(0xD8 + index * 4, 15)) {
      const std::uint32_t table = (table_address(0xD8 + index * 4) & ~3U) + static_cast<std::uint32_t>(line) * 4;
      left = static_cast<std::int16_t>(word(table));
      right = static_cast<std::int16_t>(word(table + 2));
    }
    left = std::max(left, 0);
    if (right < 0) {
      if (left >= right)
        left = 0x3FF;
      right = 0;
    }
    if (bits(0x00, 0, 3) < 2) {
      left >>= 1;
      right >>= 1;
    }
    if (outside != any) {
      right = std::min(right, dots_ - 1);
      if (left <= right)
        std::fill(inside.begin() + left, inside.begin() + right + 1, any);
    } else {
      std::fill(inside.begin(), inside.begin() + std::min(left, dots_), any);
      if (right + 1 < dots_)
        std::fill(inside.begin() + right + 1, end, any);
    }
  }
  if (windows.sprites && (windows.bits & 0x20) != 0) {
    const bool outside = (windows.bits & 0x10) != 0;
    for (std::size_t x = 0; x < static_cast<std::size_t>(dots_); ++x) {
      const bool in = sprite_shade_[x] != outside;
      inside[x] = any ? inside[x] || in : inside[x] && in;
    }
  }
}

// ---- the sprites ----

// `data` are the two bytes of the dot's pair in the frame buffer, `byte` its own.
SaturnVdp2Picture::SpriteDot SaturnVdp2Picture::sprite_dot(const SpriteRules& rules, std::uint16_t data,
                                                           std::uint8_t byte) const {
  SpriteDot dot{};
  dot.clear = true;
  const unsigned type = rules.type;
  if (rules.own_colours && (data & 0x8000) != 0) { // a colour of its own among those of the palette
    if (type >= 8 ? (data & 0xFF) == 0 : type >= 2 && rules.windows && (data & 0x7FFF) == 0)
      return dot;
    dot.coloured = true;
    dot.colour = widened(data);
    dot.priority = rules.priorities[0];
    dot.ratio = rules.ratios[0];
    dot.clear = false;
    return dot;
  }
  if (rules.bytes)
    data = static_cast<std::uint16_t>(byte | (type < 8 ? 0xFF00 : 0));
  const SpriteType& means = kSpriteTypes[type];
  const auto part = [&](unsigned from, unsigned count) {
    return static_cast<unsigned>(data) >> from & ((1U << count) - 1);
  };
  const bool shade = means.shade && (data & 0x8000) != 0;
  dot.shade = shade;
  if (rules.as_window && shade != rules.window_shade) {
    dot.shade = true;
    return dot;
  }
  const bool nothing = (data & 0x7FFF) == 0;
  dot.clear = nothing;
  dot.shadow = !nothing && part(0, means.pattern) == (1U << means.pattern) - 2;
  dot.coloured = true;
  dot.colour = colour_at(rules.colours + part(0, means.colour));
  if (!nothing || shade)
    dot.priority = rules.priorities[part(means.priority, means.priority_bits)];
  dot.calculates = true; // it has a colour of the palette
  dot.ratio = rules.ratios[part(means.ratio, means.ratio_bits)];
  return dot;
}

void SaturnVdp2Picture::draw_sprites() {
  Row<bool> outside;
  window({static_cast<std::uint8_t>(bits(0xD4, 8, 8)), false}, outside);
  const unsigned mode = bits(0x00, 0, 3);
  const bool doubled = (mode & 4) != 0 || (!sprites_.hdtv() && !sprites_.bytes() && (mode & 6) == 2);
  const bool halved = !sprites_.hdtv() && sprites_.bytes() && (mode & 6) == 0;
  const std::int32_t width = sprites_.bytes() && !sprites_.rotated() && !sprites_.hdtv() ? 1024 : 512;
  const std::int32_t height = sprites_.hdtv() || (sprites_.rotated() && sprites_.bytes()) ? 512 : 256;
  const unsigned step = doubled ? 2 : 1;
  SpriteRules rules{};
  rules.type = bits(0xE0, 0, 4);
  rules.windows = bit(0xE0, 4);
  rules.own_colours = bit(0xE0, 5);
  rules.bytes = sprites_.bytes();
  rules.as_window = rules.windows && bit(0xD4, 13);
  rules.window_shade = bit(0xD4, 12);
  rules.colours = bits(0xE6, 4, 3) << 8;
  for (unsigned at = 0; at < 8; ++at) {
    rules.priorities[at] = static_cast<std::uint8_t>(bits(0xF0 + (at & 6), (at & 1) * 8, 3));
    rules.ratios[at] = static_cast<std::uint8_t>(bits(0x100 + (at & 6), (at & 1) * 8, 5) ^ 31);
  }
  const bool rotated = sprites_.rotated();
  const std::span<const std::uint8_t> frame = sprites_.shown();
  Layer& layer = layers_[kSprites];
  constexpr SpriteDot kOutside{0, 0, 0, false, false, false, false, true};
  // Most dots have the same data as the one before.
  SpriteDot last{};
  std::uint32_t last_data = kNothing;
  const auto dots = static_cast<unsigned>(dots_);
  const auto put = [&]<unsigned kCount>(const SpriteDot& dot, unsigned from) {
    if (dot.coloured) {
      std::fill_n(layer.colour.begin() + from, kCount, dot.colour);
      std::fill_n(sprite_ratio_.begin() + from, kCount, dot.ratio);
    }
    std::fill_n(layer.priority.begin() + from, kCount, dot.priority);
    std::fill_n(layer.calculates.begin() + from, kCount, dot.calculates);
    std::fill_n(sprite_shade_.begin() + from, kCount, dot.shade);
    std::fill_n(sprite_shadow_.begin() + from, kCount, dot.shadow);
    std::fill_n(sprite_clear_.begin() + from, kCount, dot.clear);
  };
  const auto look = [&](std::uint32_t data, std::uint8_t byte) -> const SpriteDot& {
    if (const std::uint32_t both = data << 8 | byte; both != last_data) {
      last_data = both;
      last = sprite_dot(rules, static_cast<std::uint16_t>(data), byte);
    }
    return last;
  };
  // Eight bytes of the frame buffer that are alike are drawn in one go: much of a line is empty.
  const bool lone = rules.bytes && !rules.own_colours; // the byte beside it says nothing about a dot
  const bool simple = !rotated && !halved && (!rules.bytes || lone) && step == 1 && y_ >= 0 &&
                      std::none_of(outside.begin(), outside.begin() + dots_, [](bool value) { return value; });
  constexpr unsigned kBytes = 8, kWords = 4;
  const unsigned run = lone ? kBytes : kWords;
  const unsigned last_run = std::min(dots, static_cast<unsigned>(width));
  for (unsigned x = 0; x < dots; x += step) {
    if (simple && x + run <= last_run) {
      const std::uint32_t place = (static_cast<std::uint32_t>(y_ * width) + x) * (kBytes / run) &
                                  static_cast<std::uint32_t>(SaturnVdp1::kFrame - 1);
      std::uint64_t alike = 0;
      if (place + sizeof alike <= frame.size()) {
        std::memcpy(&alike, &frame[place], sizeof alike);
        if (alike == std::rotl(alike, static_cast<int>(64 / run))) {
          if (lone) {
            put.template operator()<kBytes>(look(0, frame[place]), x);
          } else {
            put.template operator()<kWords>(look(static_cast<std::uint32_t>(frame[place] << 8 | frame[place + 1]), 0),
                                            x);
          }
          x += run - 1;
          continue;
        }
      }
    }
    const auto at = static_cast<std::int32_t>(x / step);
    std::int32_t from_x = halved ? at * 2 : at, from_y = y_;
    if (rotated) {
      const std::size_t turned = std::min<std::size_t>(static_cast<std::size_t>(at), 351);
      from_x = turned_lines_[0].sprite_x[turned];
      from_y = turned_lines_[0].sprite_y[turned];
    }
    SpriteDot dot = kOutside;
    if (from_x >= 0 && from_x < width && from_y >= 0 && (!rotated || from_y < height) && !outside[x]) {
      const auto place = static_cast<std::uint32_t>(from_y * width + from_x);
      const std::uint32_t pair = place * 2 & (SaturnVdp1::kFrame - 2);
      const std::uint8_t byte = rules.bytes ? frame[place & (SaturnVdp1::kFrame - 1)] : std::uint8_t{0};
      dot = look(lone ? 0U : static_cast<std::uint32_t>(frame[pair] << 8 | frame[pair + 1]), byte);
    }
    if (step == 1) {
      put.template operator()<1>(dot, x);
    } else {
      put.template operator()<2>(dot, x);
    }
  }
}

// ---- the planes' dots ----

template <SaturnVdp2Picture::Format kFormat>
SaturnVdp2Picture::Dot SaturnVdp2Picture::dot(const Plane& plane, Fetch& fetch, std::uint32_t base, std::uint32_t at,
                                              std::uint32_t palette, bool calculates, bool priority,
                                              bool bitmap) const {
  constexpr unsigned kHalves = kFormat == Format::Colours16    ? 1
                               : kFormat == Format::Colours256 ? 2
                               : kFormat == Format::Rgb888     ? 8
                                                               : 4;
  const std::uint32_t address = base + (at * kHalves >> 1);
  if (const std::uint32_t piece = address & ~7U; piece != fetch.address) { // eight bytes at a time
    fetch.address = piece;
    const unsigned bank = address >> 17 & 3;
    fetch.readable = plane.reads_dots[bank];
    fetch.from = (piece + (bitmap ? plane.ahead[bank] : 0)) & (kMemory - 8);
  }
  const std::uint32_t place = fetch.from | (address & 7);
  std::uint32_t data = 0;
  if (fetch.readable) {
    if constexpr (kFormat == Format::Colours16)
      data = static_cast<std::uint32_t>(memory_[place]) >> ((at & 1) != 0 ? 0 : 4) & 15;
    else if constexpr (kFormat == Format::Colours256)
      data = memory_[place];
    else if constexpr (kFormat == Format::Rgb888)
      data = long_word(place);
    else
      data = word(place);
  }
  Dot result{0, 0, false};
  unsigned code = 7;
  bool marked = true;
  if constexpr (kFormat == Format::Rgb555 || kFormat == Format::Rgb888) {
    constexpr std::uint32_t kSeen = kFormat == Format::Rgb555 ? 0x8000 : 0x80000000;
    if (plane.clear && (data & kSeen) == 0)
      return result;
    result.colour = kFormat == Format::Rgb555 ? widened(static_cast<std::uint16_t>(data)) : data;
  } else {
    if constexpr (kFormat == Format::Colours2048)
      data &= 0x7FF;
    if (plane.clear && data == 0)
      return result;
    code = data >> 1 & 7;
    const std::uint32_t colour = kFormat == Format::Colours16    ? palette | data
                                 : kFormat == Format::Colours256 ? (palette & 0x700) | data
                                                                 : data;
    result.colour = colour_at((plane.colours + colour) & (colour_mode() == 1 ? 0x7FFU : 0x3FFU));
    marked = result.colour >> 31 != 0;
  }
  const bool special = (plane.codes >> code & 1) != 0;
  if (plane.calculates) {
    switch (plane.calculation_mode) {
    case 0:
      result.calculates = true;
      break;
    case 1:
      result.calculates = calculates;
      break;
    case 2:
      result.calculates = calculates && special;
      break;
    default:
      result.calculates = marked;
      break;
    }
  }
  result.priority = plane.priority;
  if (plane.priority_mode == 1) {
    result.priority = static_cast<std::uint8_t>((plane.priority & 6) | (priority ? 1 : 0));
  } else if (plane.priority_mode == 2) {
    constexpr bool kPalette = kFormat != Format::Rgb555 && kFormat != Format::Rgb888;
    result.priority = static_cast<std::uint8_t>((plane.priority & 6) | (kPalette && priority && special ? 1 : 0));
  }
  return result;
}

// Patterns of two words have the number of their first cell in bits 0 to 14, the palette from 16 on, and from 28 on
// whether they are calculated with, their priority and whether they are mirrored in either direction. Those of one word
// have the rest from a register.
std::uint32_t SaturnVdp2Picture::one_word_pattern(const Plane& plane, std::uint16_t data) const {
  const unsigned more = plane.extended ? 2 : 0, low = plane.big_cells ? 2 : 0;
  const std::uint32_t supplement = plane.supplement & 31U;
  std::uint32_t cell = (data & ((0x400U << more) - 1)) << low | supplement >> (low + more) << (10 + low + more);
  if (plane.big_cells)
    cell |= supplement & 3;
  const std::uint32_t palette = plane.format == Format::Colours16
                                    ? static_cast<std::uint32_t>(data >> 12) | (plane.supplement >> 5 & 7U) << 4
                                    : (data >> 12 & 7U) << 4;
  const std::uint32_t mirrored = plane.extended ? 0 : (data >> 10 & 3U) << 30;
  return (cell & 0x7FFF) | palette << 16 | (plane.supplement >> 8 & 3U) << 28 | mirrored;
}

template <SaturnVdp2Picture::Format kFormat>
SaturnVdp2Picture::Source SaturnVdp2Picture::pattern_source(const Plane& plane, std::uint32_t pattern, std::uint32_t y,
                                                            unsigned cell) const {
  std::uint32_t flip = 0;
  y &= 7;
  if ((pattern & 0x40000000) != 0) {
    flip = 7;
    if (plane.big_cells)
      cell ^= 1;
  }
  if ((pattern & 0x80000000) != 0) {
    y ^= 7;
    if (plane.big_cells)
      cell ^= 2;
  }
  constexpr unsigned kSize = kFormat == Format::Colours16 ? 0
                             : kFormat == Format::Rgb555  ? 2
                             : kFormat == Format::Rgb888  ? 3
                                                          : 1;
  return {((pattern & 0x7FFF) + (cell << kSize)) << 5,
          y * 8,
          flip,
          (pattern >> 16 & 0x7F) << 4,
          (pattern & 0x10000000) != 0,
          (pattern & 0x20000000) != 0,
          false};
}

template <SaturnVdp2Picture::Format kFormat>
SaturnVdp2Picture::Dot SaturnVdp2Picture::pattern_dot(const Plane& plane, Fetch& fetch, std::uint32_t x,
                                                      std::uint32_t y, unsigned cell) const {
  const Source source = pattern_source<kFormat>(plane, fetch.current, y, cell);
  return dot<kFormat>(plane, fetch, source.base, source.at + ((x & 7) ^ source.flip), source.palette, source.calculates,
                      source.priority, false);
}

// Some of the eight dots of a cell's row at once, from the `from`th on: the same as dot() for each.
template <SaturnVdp2Picture::Format kFormat>
void SaturnVdp2Picture::draw_run(const Plane& plane, Fetch& fetch, const Source& source, unsigned from, unsigned count,
                                 Layer& layer, std::size_t to) const {
  const auto put = [&layer](std::size_t place, const Dot& dot) {
    layer.colour[place] = dot.colour;
    layer.priority[place] = dot.priority;
    layer.calculates[place] = dot.calculates;
  };
  if constexpr (kFormat != Format::Colours16 && kFormat != Format::Colours256) {
    for (unsigned x = from; x < from + count; ++x)
      put(to++, dot<kFormat>(plane, fetch, source.base, source.at + (x ^ source.flip), source.palette,
                             source.calculates, source.priority, source.bitmap));
  } else {
    // The row lies within one piece of eight bytes. Its first dot is fetched as any, which finds the piece.
    put(to, dot<kFormat>(plane, fetch, source.base, source.at + (from ^ source.flip), source.palette, source.calculates,
                         source.priority, source.bitmap));
    constexpr bool kBytes = kFormat == Format::Colours256;
    const std::uint32_t row = fetch.from | ((source.base + (kBytes ? source.at : source.at >> 1)) & 7);
    const std::uint32_t palette = plane.colours + (kBytes ? source.palette & 0x700 : source.palette);
    const std::uint32_t mask = colour_mode() == 1 ? 0x7FF : 0x3FF;
    const auto priority_with = [&](bool special) {
      const bool high = source.priority && (plane.priority_mode == 1 || (plane.priority_mode == 2 && special));
      return plane.priority_mode == 1 || plane.priority_mode == 2
                 ? static_cast<std::uint8_t>((plane.priority & 6) | (high ? 1 : 0))
                 : plane.priority;
    };
    const std::array<std::uint8_t, 2> priorities{priority_with(false), priority_with(true)};
    // Mostly it is a whole row of a cell, and often an empty one.
    if (count == 8 && fetch.readable) {
      std::uint64_t row_data = 0;
      std::memcpy(&row_data, &memory_[row], kBytes ? 8 : 4);
      if (plane.clear && row_data == 0) {
        std::fill_n(&layer.colour[to], 8, 0U);
        std::fill_n(&layer.priority[to], 8, std::uint8_t{0});
        std::fill_n(&layer.calculates[to], 8, false);
        return;
      }
      if (plane.priority_mode != 2 && (!plane.calculates || plane.calculation_mode < 2)) {
        const bool calculates = plane.calculates && (plane.calculation_mode == 0 || source.calculates);
        for (unsigned x = 0; x < 8; ++x) {
          const std::uint32_t at = x ^ source.flip;
          const std::uint32_t data =
              kBytes ? memory_[row + at] : static_cast<std::uint32_t>(memory_[row + (at >> 1)]) >> (~at & 1) * 4 & 15;
          const bool seen = data != 0 || !plane.clear;
          layer.colour[to + x] = seen ? colour_at((palette + data) & mask) : 0;
          layer.priority[to + x] = seen ? priorities[0] : std::uint8_t{0};
          layer.calculates[to + x] = seen && calculates;
        }
        return;
      }
    }
    for (unsigned x = from + 1; x < from + count; ++x) {
      ++to;
      const std::uint32_t at = x ^ source.flip;
      std::uint32_t data = 0;
      if (fetch.readable)
        data = kBytes ? memory_[row + at] : static_cast<std::uint32_t>(memory_[row + (at >> 1)]) >> (~at & 1) * 4 & 15;
      if (plane.clear && data == 0) {
        put(to, {0, 0, false});
        continue;
      }
      const std::uint32_t colour = colour_at((palette + data) & mask);
      const bool special = (plane.codes >> (data >> 1 & 7) & 1) != 0;
      bool calculates = plane.calculates;
      if (calculates && plane.calculation_mode != 0)
        calculates = plane.calculation_mode == 1   ? source.calculates
                     : plane.calculation_mode == 2 ? source.calculates && special
                                                   : colour >> 31 != 0;
      put(to, {colour, priorities[special ? 1 : 0], calculates});
    }
  }
}

// `plane_shift` is 1 for a map of two by two planes, 2 for one of four by four; `size` how many pages a plane has.
// Reads the pattern there, if it isn't the last one, and answers which of a large one's four cells it is.
unsigned SaturnVdp2Picture::find_cell(const Plane& plane, Fetch& fetch, std::uint32_t x, std::uint32_t y,
                                      const std::array<std::uint32_t, 16>& pages, unsigned plane_shift,
                                      unsigned size) const {
  const unsigned wide_plane = size & 1, high_plane = size >> 1;
  const std::uint32_t map_mask = (1U << plane_shift) - 1;
  const std::uint32_t map_x = x >> (9 + wide_plane) & map_mask, map_y = y >> (9 + high_plane) & map_mask;
  const std::uint32_t base = pages[map_x + (map_y << plane_shift)];
  const unsigned bank = base >> 17 & 3;
  x += plane.ahead[bank];
  const unsigned big = plane.big_cells ? 1 : 0, long_names = plane.two_words ? 1 : 0;
  const std::uint32_t page = (x >> 9 & wide_plane) + ((y >> 9 & high_plane) << 1);
  const std::uint32_t index = (x >> 3 & 63) >> big | (y >> 3 & 63) >> big << (6 - big);
  const std::uint32_t cell_x = x >> 3 & big, cell_y = y >> 3 & big;
  if (fetch.index != index) {
    fetch.index = index;
    const std::uint32_t address = base + (page << (13 - big * 2 + long_names)) + (index << (1 + long_names));
    std::uint32_t pattern = 0;
    if (plane.reads_names[address >> 17 & 3])
      pattern = plane.two_words ? long_word(address) : one_word_pattern(plane, word(address));
    fetch.current = plane.late[bank] ? fetch.next : pattern;
    fetch.next = pattern;
  } else if (big != 0 && plane.late[bank] && fetch.cell != cell_x) { // the halves of a large one come one by one
    fetch.cell = cell_x;
    if (cell_x == 1)
      fetch.current = fetch.next;
  }
  return cell_x + cell_y * 2;
}

template <SaturnVdp2Picture::Format kFormat>
SaturnVdp2Picture::Dot SaturnVdp2Picture::bitmap_dot(const Plane& plane, Fetch& fetch, std::uint32_t base,
                                                     std::uint32_t x, std::uint32_t y) const {
  return dot<kFormat>(plane, fetch, base, (y & (plane.height - 1)) * plane.width + (x & (plane.width - 1)),
                      plane.bitmap_palette, plane.bitmap_calculates, plane.bitmap_priority, true);
}

template <SaturnVdp2Picture::Format kFormat>
void SaturnVdp2Picture::draw_scrolled(unsigned index) {
  const Plane& plane = planes_[index];
  const unsigned which = index - 1;
  Scrolled& scrolled = scrolled_[which];
  Fetch& fetch = fetches_[which];
  Layer& layer = layers_[index + 1];
  Row<bool> outside;
  window(plane.windows, outside);

  const unsigned at = which < 2 ? 0x70 + which * 16 : 0x90 + (which - 2) * 4;
  const std::uint32_t start_x = which < 2 ? bits(at, 0, 11) << 8 | bits(at + 2, 8, 8) : bits(at, 0, 11) << 8;
  const std::uint32_t start_y = which < 2 ? bits(at + 4, 0, 11) << 8 | bits(at + 6, 8, 8) : bits(at + 2, 0, 11) << 8;
  std::uint32_t x = scrolled.x + start_x;
  const std::uint32_t y = scrolled.y + start_y;
  const std::uint32_t bitmap = bits(0x3C, which * 4, 3) << 17;
  const unsigned size = bits(0x3A, which * 2, 2);

  // Every column may have its own place.
  const bool columns = which < 2 && bit(0x9A, which * 8);
  const bool late = which < 2 && cell_scroll_late_[which], twice = which < 2 && cell_scroll_twice_[which];
  std::uint32_t table = columns ? (table_address(0x9C) & ~3U) + cell_scroll_first_[which] : 0;
  const auto next_column = [&](bool first) {
    if (first && twice && late)
      return scrolled.cell_scroll;
    const std::uint32_t value = long_word(table) >> 8 & 0x7FFFF;
    if (!first || !twice)
      table += cell_scroll_step_;
    const std::uint32_t before = std::exchange(scrolled.cell_scroll, value);
    return late ? before : value;
  };
  std::uint32_t column = x >> 11, column_y = columns ? next_column(true) : 0;
  const unsigned mosaic = plane.mosaic ? bits(0x22, 8, 4) + 1 : 1;
  unsigned held = 0;
  // The row of eight dots, in a cell or in the bitmap, that has the dot at x.
  const auto find_source = [&]() -> Source {
    const std::uint32_t from_x = x >> 8, from_y = (y + column_y) >> 8;
    if (!plane.bitmap) {
      const unsigned cell = find_cell(plane, fetch, from_x, from_y, pages_[which], 1, size);
      return pattern_source<kFormat>(plane, fetch.current, from_y, cell);
    }
    return {bitmap,
            (from_y & (plane.height - 1)) * plane.width + (from_x & (plane.width - 8)),
            0,
            plane.bitmap_palette,
            plane.bitmap_calculates,
            plane.bitmap_priority,
            true};
  };
  // A picture that is much smaller or in mosaic goes dot by dot. Its row and often the dot itself are those of the last
  // one.
  Source row{};
  Dot last{};
  std::uint32_t row_x = kNothing, last_x = kNothing;
  const auto fetch_dot = [&]() -> const Dot& {
    const std::uint32_t from_x = x >> 8;
    if (from_x != last_x) {
      last_x = from_x;
      if (from_x >> 3 != row_x) {
        row_x = from_x >> 3;
        row = find_source();
      }
      // Part by part: a copy of the whole waits until the parts written singly have reached the memory.
      const Dot found = dot<kFormat>(plane, fetch, row.base, row.at + ((from_x & 7) ^ row.flip), row.palette,
                                     row.calculates, row.priority, row.bitmap);
      last.colour = found.colour;
      last.priority = found.priority;
      last.calculates = found.calculates;
    }
    return last;
  };
  // A picture of its own size is drawn eight dots at a time, up to where a window begins.
  constexpr std::uint32_t kOwnSize = 0x100;
  const bool by_cells = scrolled.step == kOwnSize && !plane.mosaic;
  const auto draw_cell = [&](std::size_t to) {
    const std::uint32_t from_x = x >> 8;
    const std::size_t most = std::min<std::size_t>(8 - (from_x & 7), static_cast<std::size_t>(dots_) - to);
    std::size_t count = 1;
    while (count < most && !outside[to + count])
      ++count;
    draw_run<kFormat>(plane, fetch, find_source(), from_x & 7, static_cast<unsigned>(count), layer, to);
    return count;
  };
  // One of another size takes the eight dots of each row and spreads them over its place in the line.
  Layer eight;
  const auto draw_scaled = [&](std::size_t to) {
    const std::uint32_t row_end = ((x >> 11) + 1) << 11;
    const std::size_t left = static_cast<std::size_t>(dots_) - to;
    const std::size_t count =
        scrolled.step == 0 ? left : std::min<std::size_t>((row_end - x + scrolled.step - 1) / scrolled.step, left);
    const auto hidden = static_cast<std::size_t>(std::count(outside.begin() + to, outside.begin() + to + count, true));
    if (hidden == count) {
      std::fill_n(layer.priority.begin() + to, count, std::uint8_t{0});
      return count;
    }
    draw_run<kFormat>(plane, fetch, find_source(), 0, 8, eight, 0);
    std::uint32_t from = x;
    for (std::size_t at = to; at < to + count; ++at, from += scrolled.step) {
      const std::size_t which_dot = from >> 8 & 7;
      if (hidden != 0 && outside[at]) {
        layer.priority[at] = 0;
        continue;
      }
      layer.colour[at] = eight.colour[which_dot];
      layer.priority[at] = eight.priority[which_dot];
      layer.calculates[at] = eight.calculates[which_dot];
    }
    return count;
  };
  const bool scaled = !by_cells && !plane.mosaic && scrolled.step <= 2 * kOwnSize;
  for (std::size_t to = 0; to < static_cast<std::size_t>(dots_); ++to, x += scrolled.step) {
    if (plane.mosaic) {
      const bool same = held != 0;
      held = held + 1 >= mosaic ? 0 : held + 1;
      if (same) {
        layer.colour[to] = layer.colour[to - 1];
        layer.priority[to] = layer.priority[to - 1];
        layer.calculates[to] = layer.calculates[to - 1];
        continue;
      }
    } else if (columns && x >> 11 != column) {
      column = x >> 11;
      column_y = next_column(false);
    }
    if (scaled) {
      const std::size_t more = draw_scaled(to) - 1;
      to += more;
      x += static_cast<std::uint32_t>(more) * scrolled.step;
      continue;
    }
    if (outside[to]) {
      layer.priority[to] = 0;
      continue;
    }
    if (by_cells) {
      const std::size_t more = draw_cell(to) - 1;
      to += more;
      x += static_cast<std::uint32_t>(more) * kOwnSize;
      continue;
    }
    const Dot& dot = fetch_dot();
    layer.colour[to] = dot.colour;
    layer.priority[to] = dot.priority;
    layer.calculates[to] = dot.calculates;
  }
  if (!plane.bitmap) { // the chip reads one more, which counts if it comes late
    if (!plane.mosaic && columns && x >> 11 != column)
      column_y = next_column(false);
    (void)fetch_dot();
  }
}

unsigned SaturnVdp2Picture::turned_by(unsigned x) const {
  switch (bits(0xB0, 0, 2)) {
  case 0:
    return 0;
  case 1:
    return 1;
  case 2:
    return bit(0xB4, 0) && turned_lines_[0].clear[x] ? 1 : 0;
  default:
    return turned_window_[x] ? 1 : 0;
  }
}

// The line colour under a turned plane may come with the coefficients.
void SaturnVdp2Picture::turned_line_colour(unsigned index, unsigned x, unsigned by) {
  const bool both = bit(0x20, 5);
  const unsigned mode = bits(0xB0, 0, 2);
  const bool uses = mode >= 2 || mode == by;
  const unsigned from = mode == 1 ? (both ? 0 : 1) : mode == 3 && !both ? by : 0;
  const bool has = uses && bit(0xB4, from * 8) && bit(0xB4, from * 8 + 4);
  turned_colours_[index][x] = has ? turned_lines_[from].line_colour[x] : line_colour_;
}

template <SaturnVdp2Picture::Format kFormat>
void SaturnVdp2Picture::draw_turned(unsigned index) {
  const Plane& plane = planes_[index];
  Layer& layer = layers_[index + 1];
  Row<bool> outside;
  window(plane.windows, outside);
  const unsigned step = wide() ? 2 : 1;
  const unsigned mosaic = plane.mosaic && !plane.bitmap ? bits(0x22, 8, 4) + 1 : 1;
  unsigned held = 0;
  const auto store = [&](std::size_t to, const Dot& dot) {
    for (std::size_t at = to; at < to + step; ++at) {
      layer.colour[at] = dot.colour;
      layer.priority[at] = outside[at] ? std::uint8_t{0} : dot.priority;
      layer.calculates[at] = dot.calculates;
    }
  };
  constexpr Dot kClear{0, 0, false};
  // What the registers say about each of the two turns.
  struct Turn {
    bool uses_clear;
    unsigned size, beyond;
    std::uint32_t end_x, end_y, bitmap;
    std::uint32_t cell_x, cell_y; // of the dot before, times eight
    unsigned cell;
  };
  std::array<Turn, 2> turns{};
  for (unsigned by = 0; by < 2; ++by) {
    Turn& turn = turns[by];
    turn.uses_clear = bit(0xB4, by * 8);
    turn.size = bits(0x3A, 8 + by * 4, 2);
    turn.beyond = bits(0x3A, 10 + by * 4, 2);
    turn.end_x = turn.beyond == 3 ? 512 : plane.bitmap ? plane.width : 2048U << (turn.size & 1);
    turn.end_y = turn.beyond == 3 ? 512 : plane.bitmap ? plane.height : 2048U << (turn.size >> 1);
    turn.bitmap = bits(0x3E, by * 4, 3) << 17;
    turn.cell_x = turn.cell_y = kNothing;
  }
  const unsigned chosen = index == 0 ? bits(0xB0, 0, 2) : 1; // 2 by the coefficients, 3 by the window
  for (unsigned x = 0; x < static_cast<unsigned>(dots_) / step; ++x) {
    const std::size_t to = std::size_t{x} * step;
    if (mosaic > 1) {
      const bool same = held != 0;
      held = held + 1 >= mosaic ? 0 : held + 1;
      if (same) {
        store(to, {layer.colour[to - 1], layer.priority[to - 1], layer.calculates[to - 1]});
        if (plane.line_colour)
          turned_colours_[index][x] = turned_colours_[index][x - 1];
        continue;
      }
    }
    const unsigned by = chosen < 2 ? chosen : turned_by(x);
    const TurnedLine& line = turned_lines_[by];
    Turn& turn = turns[by];
    if ((turn.uses_clear && line.clear[x]) || (outside[to] && outside[to + step - 1])) {
      store(to, kClear);
      continue;
    }
    const auto from_x = static_cast<std::uint32_t>(line.x[x]), from_y = static_cast<std::uint32_t>(line.y[x]);
    Fetch& fetch = fetches_[4 + by];
    if (turn.beyond == 0 || (from_x < turn.end_x && from_y < turn.end_y)) {
      if (plane.bitmap) {
        store(to, bitmap_dot<kFormat>(plane, fetch, turn.bitmap, from_x, from_y));
      } else {
        // The next dot is mostly in the same cell.
        if (from_x >> 3 != turn.cell_x || from_y >> 3 != turn.cell_y) {
          turn.cell_x = from_x >> 3;
          turn.cell_y = from_y >> 3;
          turn.cell = find_cell(plane, fetch, from_x, from_y, turned_pages_[by][index], 2, turn.size);
        }
        store(to, pattern_dot<kFormat>(plane, fetch, from_x, from_y, turn.cell));
      }
    } else if (turn.beyond == 1 && !plane.bitmap) { // one pattern all over
      Fetch& around = fetches_[4 + index];
      around.current = one_word_pattern(plane, reg(0xB8 + by * 2));
      turns[index].cell_x = kNothing;
      store(to, pattern_dot<kFormat>(plane, around, from_x, from_y, 0));
    } else {
      store(to, kClear);
      continue;
    }
    if (plane.line_colour)
      turned_line_colour(index, x, by);
  }
}

void SaturnVdp2Picture::draw_plane(unsigned index, bool turned) {
  const auto draw = [&]<Format kFormat>() {
    if (turned)
      draw_turned<kFormat>(index);
    else
      draw_scrolled<kFormat>(index);
  };
  switch (planes_[index].format) {
  case Format::Colours16:
    draw.template operator()<Format::Colours16>();
    break;
  case Format::Colours256:
    draw.template operator()<Format::Colours256>();
    break;
  case Format::Colours2048:
    draw.template operator()<Format::Colours2048>();
    break;
  case Format::Rgb555:
    draw.template operator()<Format::Rgb555>();
    break;
  case Format::Rgb888:
    draw.template operator()<Format::Rgb888>();
    break;
  }
}

// ---- the line ----

void SaturnVdp2Picture::draw_line() {
  if (colours_stale_)
    make_colours();
  if (accesses_stale_)
    find_accesses();
  back_colour_ = widened(word(table_address(0xAC) + (bit(0xAC, 15) ? static_cast<std::uint32_t>(y_) * 2 : 0)));
  const int row = interlaced() && !monitor_ ? y_ * 2 + (odd_ ? 1 : 0) : y_;
  if (row >= lines_ || row >= kMostLines)
    return;
  if (!shown_) {
    const std::uint32_t colour = back_border_ ? back_colour_ : 0;
    std::fill_n(pixels_.begin() + row * dots_, dots_,
                0xFF000000 | (colour & 0xFF) << 16 | (colour & 0xFF00) | (colour >> 16 & 0xFF));
    return;
  }
  read_planes();
  line_colour_ = colour_at(word(table_address(0xA8) + (bit(0xA8, 15) ? static_cast<std::uint32_t>(y_) * 2 : 0)));
  const bool turned = bit(0x20, 4), second_turned = bit(0x20, 5);
  if (turned || second_turned || sprites_.rotated())
    turn_line();
  for (unsigned plane = 0; plane < 4; ++plane)
    scroll_line(plane);
  for (Fetch& fetch : fetches_)
    fetch.index = fetch.cell = fetch.address = kNothing;

  draw_sprites();
  window({static_cast<std::uint8_t>(bits(0xD6, 0, 8)), false}, turned_window_);
  if (planes_[0].on)
    draw_plane(0, true);
  if (planes_[1].on && second_turned)
    draw_plane(1, true);
  for (unsigned plane = 1; plane < kPlanes; ++plane)
    if (planes_[plane].on && !(plane == 1 && second_turned) &&
        !(planes_[plane].mosaic && scrolled_[plane - 1].mosaic_line > 0))
      draw_plane(plane, false);
  compose();

  for (unsigned plane = 0; plane < 4; ++plane) {
    Scrolled& scrolled = scrolled_[plane];
    const std::uint32_t down = plane < 2 ? bits(0x7C + plane * 16, 0, 3) << 8 | bits(0x7E + plane * 16, 8, 8) : 0x100;
    scrolled.y += double_density() ? down * 2 : down;
    if (bit(0x22, plane) && ++scrolled.mosaic_line > bits(0x22, 12, 4))
      scrolled.mosaic_line = 0;
  }
}

// The three topmost layers of each dot, and what the colours of the first do with those below.
void SaturnVdp2Picture::compose() {
  Row<bool> still;
  window({static_cast<std::uint8_t>(bits(0xD6, 8, 8)), true}, still);

  const auto dots = static_cast<std::size_t>(dots_);
  std::array<unsigned, kLayers> seen{};
  std::size_t count = 0;
  for (unsigned layer = 0; layer < kBack; ++layer) {
    if (layer != kSprites && !planes_[layer - 1].on)
      continue;
    std::uint64_t any = 0;
    for (std::size_t x = 0; x < dots; x += 8)
      any |= eight_at(&layers_[layer].priority[x]);
    if (any != 0)
      seen[count++] = layer;
  }

  const unsigned mode = bits(0x00, 0, 3), sprite_value = bits(0xE0, 8, 3), sprite_when = bits(0xE0, 12, 2);
  const bool narrow = mode < 2, only_rgb = !narrow && colour_mode() > 0;
  const bool gradated = narrow && colour_mode() == 0 && bit(0xEC, 15), extended = narrow && bit(0xEC, 10);
  const bool added = bit(0xEC, 8), second_ratio = bit(0xEC, 9), line_calculated = bit(0xEC, 5);
  const bool sprites_calculate = bit(0xEC, 6), sprite_windows = bit(0xE0, 4);
  constexpr std::array<unsigned, 8> kGradated{0, 1, 2, 7, 3, 4, 5, 7};
  const unsigned gradated_layer = kGradated[bits(0xEC, 12, 3)];
  const auto line_ratio = static_cast<int>(bits(0x10E, 0, 5) ^ 31),
             back_ratio = static_cast<int>(bits(0x10E, 8, 5) ^ 31);

  // Which of the two sets of offsets a layer's colours get, if any.
  constexpr std::array<unsigned, kLayers> kOffsetBit{6, 4, 0, 1, 2, 3, 5};
  std::array<std::array<int, 3>, kLayers> offsets{};
  std::array<bool, kLayers> offset{};
  for (unsigned layer = 0; layer < kLayers; ++layer) {
    if (!bit(0x110, kOffsetBit[layer]))
      continue;
    const unsigned at = bit(0x112, kOffsetBit[layer]) ? 0x11A : 0x114;
    for (unsigned part = 0; part < 3; ++part) {
      offsets[layer][part] = signed_bits(reg(at + part * 2), 0, 9);
      offset[layer] = offset[layer] || offsets[layer][part] != 0;
    }
  }

  const auto colour_of = [&](unsigned layer, std::size_t x) {
    return layer == kBack ? back_colour_ : layers_[layer].colour[x];
  };
  const auto calculates = [&](unsigned layer, std::size_t x) {
    if (layer == kBack)
      return line_calculated;
    if (layer != kSprites) {
      const Plane& plane = planes_[layer - 1];
      return plane.calculates && !(only_rgb && plane.format < Format::Rgb555);
    }
    const Layer& sprites = layers_[kSprites];
    if (!sprites_calculate || (only_rgb && sprites.calculates[x]))
      return false;
    switch (sprite_when) {
    case 0:
      return sprites.priority[x] <= sprite_value;
    case 1:
      return sprites.priority[x] == sprite_value;
    case 2:
      return sprites.priority[x] >= sprite_value;
    default:
      return sprites.colour[x] >> 31 != 0;
    }
  };

  // The highest priority is on top, and of those with the same one the first layer.
  constexpr std::uint8_t kNone = kBack ^ 7U;
  std::array<Row<std::uint8_t>, 3> orders;
  for (Row<std::uint8_t>& order : orders)
    std::fill_n(order.begin(), dots, kNone);
  Row<std::uint8_t> plain; // 1 where no sprite darkens it
  for (std::size_t x = 0; x < dots; x += 8) {
    const std::uint64_t value = (eight_at(&sprite_shadow_[x]) | eight_at(&sprite_shade_[x])) ^ kOnes;
    std::memcpy(&plain[x], &value, sizeof value);
  }
  for (std::size_t at = 0; at < count; ++at) {
    const unsigned layer = seen[at];
    const std::uint64_t low = (layer ^ 7U) * kOnes;
    for (std::size_t x = 0; x < dots; x += 8) {
      const std::uint64_t priorities = eight_at(&layers_[layer].priority[x]); // up to 7
      std::uint64_t keys = (priorities << 3 | low) & where_set(priorities);
      if (layer == kSprites)
        keys &= ~where_set(eight_at(&sprite_clear_[x]) | eight_at(&sprite_shadow_[x]));
      put_in_order(&orders[0][x], &orders[1][x], &orders[2][x], keys);
    }
  }
  // The colours of each layer, and whether any of them may be mixed with those below, by the low bits of its keys.
  std::array<bool, 8> mixes{};
  std::array<const std::uint32_t*, 8> colours{};
  std::array<const bool*, 8> marked{};
  Dots back;
  std::fill_n(back.begin(), dots, back_colour_);
  Row<bool> all;
  std::fill_n(all.begin(), dots, true);
  for (unsigned layer = 0; layer < kLayers; ++layer) {
    const bool plane = layer != kBack && layer != kSprites;
    mixes[layer ^ 7U] = layer == kBack ? line_calculated : layer == kSprites ? sprites_calculate : calculates(layer, 0);
    colours[layer ^ 7U] = layer == kBack ? back.data() : layers_[layer].colour.data();
    marked[layer ^ 7U] = plane ? layers_[layer].calculates.data() : all.data();
  }

  // As the screen has it: the layer's offsets on its three parts, and red where blue is.
  const auto shown = [&](std::uint32_t colour, unsigned layer) {
    if (!offset[layer])
      return 0xFF000000 | (colour & 0xFF) << 16 | (colour & 0xFF00) | (colour >> 16 & 0xFF);
    const auto part = [&](unsigned which) {
      const int value = static_cast<int>(colour >> which * 8 & 0xFF) + offsets[layer][which];
      return static_cast<std::uint32_t>(std::clamp(value, 0, 255));
    };
    return 0xFF000000 | part(0) << 16 | part(1) << 8 | part(2);
  };

  const int row = interlaced() && !monitor_ ? y_ * 2 + (odd_ ? 1 : 0) : y_;
  std::uint32_t* const out = pixels_.data() + static_cast<std::size_t>(row) * dots;
  constexpr std::size_t kRun = 8;
  for (std::size_t x = 0; x < dots; ++x) {
    // Often eight dots are of one layer, which isn't mixed with any.
    if (const std::uint64_t first = orders[0][x]; x + kRun <= dots && eight_at(&orders[0][x]) == first * kOnes &&
                                                  !mixes[first & 7] && eight_at(&plain[x]) == kOnes) {
      const std::uint32_t* const from = colours[first & 7] + x;
      if (const auto layer = static_cast<unsigned>(first & 7) ^ 7U; !offset[layer]) {
        for (std::size_t dot = 0; dot < kRun; ++dot) {
          out[x + dot] = 0xFF000000 | (from[dot] & 0xFF) << 16 | (from[dot] & 0xFF00) | (from[dot] >> 16 & 0xFF);
        }
      } else {
        for (std::size_t dot = 0; dot < kRun; ++dot) {
          out[x + dot] = shown(from[dot], layer);
        }
      }
      x += kRun - 1;
      continue;
    }
    if (const unsigned topmost = orders[0][x] & 7U;
        plain[x] != 0 && (!mixes[topmost] || still[x] || !marked[topmost][x])) {
      out[x] = shown(colours[topmost][x], topmost ^ 7U);
      continue;
    }
    const std::array<unsigned, 3> order{orders[0][x], orders[1][x], orders[2][x]};
    const unsigned top = (order[0] & 7) ^ 7;
    unsigned second = (order[1] & 7) ^ 7;
    std::uint32_t colour = colour_of(top, x);

    const bool plane_calculates = top == kSprites || top == kBack || layers_[top].calculates[x];
    if (!still[x] && plane_calculates && calculates(top, x)) {
      std::uint32_t below = colour_of(second, x);
      // The line colour comes between the two.
      bool lined = false;
      std::uint32_t line = line_colour_;
      if (!gradated && top != kBack) {
        lined = top == kSprites ? bit(0xE8, 5) : planes_[top - 1].line_colour;
        if (lined && (top == 1 || (top == 2 && bit(0x20, 5))))
          line = turned_colours_[top - 1][wide() ? x / 2 : x];
      }
      if (gradated) {
        if (gradated_layer < kBack && (top == gradated_layer || second == gradated_layer)) {
          second = gradated_layer;
          const Dots& own = layers_[gradated_layer].colour;
          below = x == 0   ? own[0]
                  : x == 1 ? averaged(own[0], own[1])
                           : averaged(averaged(own[x - 2], own[x - 1]), own[x]);
        }
      } else if (extended) {
        if (calculates(second, x))
          below = averaged(below, colour_of((order[2] & 7) ^ 7, x));
        if (lined)
          below = line_calculated ? averaged(below, line) : line;
      } else if (lined) {
        below = line;
      }
      if (added) {
        colour = mixed(colour, below, [](int one, int other) { return one + other; });
      } else {
        const unsigned whose = second_ratio ? second : top;
        const int ratio = second_ratio && lined ? line_ratio
                          : whose == kSprites   ? sprite_ratio_[x]
                          : whose == kBack      ? back_ratio
                                                : planes_[whose - 1].ratio;
        colour = mixed(colour, below, [ratio](int one, int other) { return other + ((one - other) * ratio >> 5); });
      }
    }

    // A sprite that is a shadow, or marked as one, darkens what is under it.
    if (layers_[kSprites].priority[x] >= order[0] >> 3 &&
        (sprite_shadow_[x] || (!sprite_windows && sprite_shade_[x]))) {
      const bool darker = top == kSprites ? sprite_shade_[x] : top == kBack ? bit(0xE2, 5) : planes_[top - 1].shadowed;
      if (darker)
        colour = colour >> 1 & 0x7F7F7F;
    }
    out[x] = shown(colour, top);
  }
}

} // namespace vitrine::devices
