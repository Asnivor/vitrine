// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Aaron Giles
// Derived from: MAME @ db241df3f0 src/mame/atari/jagobj.ipp
// Modifications: Copyright (C) 2026 Vitrine contributors

// An object is of one, two or three phrases of 64 bits:
//
//   every   63-43 data, 42-24 link, 23-14 height, 13-3 line, 2-0 kind (bitmap, scaled, GPU, branch, stop)
//   bitmap  54-49 first pixel, 48 release, 47 transparent, 46 add, 45 mirrored, 44-38 colours, 37-28 width,
//           27-18 step to the next line, 17-15 pitch, 14-12 depth, 11-0 column
//   scaled  23-16 rest, 15-8 vertical scale, 7-0 horizontal scale, all with five bits of fraction
//
// The costs are those measured on consoles, from Budfolk's Atari Jaguar Almanac. See docs/jaguar.md.

#include "cores/jaguar/object_processor.h"

#include <algorithm>

namespace vitrine::cores::jaguar {
namespace {

constexpr int kDrawnTicks = 9;
constexpr int kScaledTicks = 11;
constexpr int kLeastScaledTicks = 20;
constexpr int kPassedTicks = 5;
constexpr int kScaledPassedTicks = 8;
constexpr int kBranchTicks = 4;
constexpr int kCartridgePhraseTicks = 12; // two reads of 32 bits
constexpr std::uint32_t kLinkBits = 0x3FFFF8;

constexpr std::uint32_t field(std::uint64_t phrase, int from, int count) {
  return static_cast<std::uint32_t>(phrase >> from & ((std::uint64_t{1} << count) - 1));
}

// Cyan and red are each four bits with a sign, the intensity eight; none of them wraps.
std::uint16_t add_pixel(std::uint16_t to, std::uint16_t what) {
  const auto nibble = [](int base, int step) { return std::clamp(base + (step ^ 8) - 8, 0, 15); };
  const int cyan = nibble(to >> 12, what >> 12);
  const int red = nibble(to >> 8 & 15, what >> 8 & 15);
  const int light = std::clamp((to & 0xFF) + static_cast<std::int8_t>(what & 0xFF), 0, 255);
  return static_cast<std::uint16_t>(cyan << 12 | red << 8 | light);
}

} // namespace

struct ObjectProcessor::Bitmap {
  std::uint32_t data;
  std::uint32_t pitch;
  int depth; // the logarithm: 0 is one bit, 5 is 32
  int first;
  int count;
  int x;
  int step;
  std::uint16_t colour_base;
  std::uint16_t colour_mask;
  bool transparent;
  bool adds;

  [[nodiscard]] int per_phrase() const { return 64 >> depth; }
};

int ObjectProcessor::phrase_ticks(std::uint32_t address, int ram_ticks) {
  return address >= Memory::kCartridgeStart ? kCartridgePhraseTicks : ram_ticks;
}

ObjectProcessor::Outcome ObjectProcessor::begin(std::uint32_t line, bool second_half, bool interlaced, int limit) {
  line_ = line;
  second_half_ = second_half;
  interlaced_ = interlaced;
  waiting_ = false;
  pointer_ = list_ & 0xFFFFF8;
  left_ = limit;
  return run();
}

ObjectProcessor::Outcome ObjectProcessor::write_flag(bool value) {
  flag_ = value;
  if (!waiting_)
    return {};
  waiting_ = false;
  return run();
}

ObjectProcessor::Outcome ObjectProcessor::run() {
  Outcome outcome;
  while (outcome.ticks < left_) {
    const auto object = memory_.read<std::uint64_t>(pointer_);
    switch (object & 7) {
    case 0:
      pointer_ = bitmap(pointer_, object, false, outcome.ticks);
      break;
    case 1:
      pointer_ = bitmap(pointer_, object, true, outcome.ticks);
      break;
    case 2:
      object_ = object;
      pointer_ += 8;
      outcome.ticks += kBranchTicks;
      outcome.calls_gpu = waiting_ = true;
      left_ -= outcome.ticks;
      return outcome;
    case 3:
      outcome.ticks += kBranchTicks;
      pointer_ = branches(object) ? (pointer_ & ~kLinkBits) | field(object, 24, 19) << 3 : pointer_ + 8;
      break;
    case 4:
      object_ = object;
      outcome.ticks += kBranchTicks;
      outcome.calls_host = (object & 8) != 0;
      return outcome;
    default: // there are none, and it stops
      return outcome;
    }
    pointer_ &= 0xFFFFF8;
  }
  return outcome;
}

bool ObjectProcessor::branches(std::uint64_t object) const {
  const std::uint32_t line = field(object, 3, 11);
  switch (field(object, 14, 3)) {
  case 0:
    return line == line_ || line == 0x7FF;
  case 1:
    return line > line_;
  case 2:
    return line < line_;
  case 3:
    return flag_;
  case 4:
    return second_half_;
  default:
    return false;
  }
}

std::uint32_t ObjectProcessor::bitmap(std::uint32_t address, std::uint64_t first, bool scaled, int& ticks) {
  const std::uint32_t next = (address & ~kLinkBits) | field(first, 24, 19) << 3;
  const std::uint32_t height = field(first, 14, 10);
  // The other phrases' addresses aren't added up: an object in the wrong place gets its first one again.
  const std::uint32_t third_at = (address & ~0x1FU) | 0x10;
  const std::uint64_t third = scaled ? memory_.read<std::uint64_t>(third_at) : 0;
  const auto rest = static_cast<int>(field(third, 16, 8));
  if (line_ < field(first, 3, 11) || (height == 0 && rest == 0)) {
    ticks += scaled ? kScaledPassedTicks : kPassedTicks;
    return next;
  }

  const auto second = memory_.read<std::uint64_t>(address | 8);
  Bitmap object{};
  object.data = field(first, 43, 21) << 3;
  object.pitch = field(second, 15, 3) * 8;
  object.depth = std::min(static_cast<int>(field(second, 12, 3)), 5);
  object.first = static_cast<int>(field(second, 49, 6)) >> object.depth;
  object.count = static_cast<int>(std::max(field(second, 28, 10), 1U)) << (6 - object.depth);
  object.step = field(second, 45, 1) != 0 ? -1 : 1;
  object.x = (static_cast<int>(field(second, 0, 12)) ^ 0x800) - 0x800 + object.first * object.step;
  // The object's own seven bits are the upper ones of the colour's number, as far as its pixels leave room.
  object.colour_mask = static_cast<std::uint16_t>((1U << (1U << std::min(object.depth, 3))) - 1);
  object.colour_base = static_cast<std::uint16_t>(field(second, 38, 7) << 1 & 0xFF & ~object.colour_mask);
  object.transparent = field(second, 47, 1) != 0;
  object.adds = field(second, 46, 1) != 0;

  const std::uint32_t width = field(second, 18, 10);
  std::uint32_t lines = interlaced_ ? 2 : 1;
  if (scaled) {
    int drawn = kScaledTicks;
    draw_scaled(object, field(third, 0, 8), drawn);
    ticks += std::max(drawn, kLeastScaledTicks);
    const auto scale = static_cast<int>(field(third, 8, 8));
    int left = rest - (interlaced_ ? 0x40 : 0x20);
    lines = 0;
    while (left <= 0 && scale != 0) {
      left += scale;
      ++lines;
    }
    if (lines > height) {
      lines = height;
      left = 0;
    }
    memory_.write<std::uint64_t>(third_at, (third & ~std::uint64_t{0xFF0000}) | static_cast<std::uint64_t>(left & 0xFF)
                                                                                    << 16);
  } else {
    ticks += kDrawnTicks;
    draw(object, ticks);
    lines = std::min(lines, height);
  }
  const std::uint64_t data = field(first, 43, 21) + std::uint64_t{lines} * width;
  memory_.write<std::uint64_t>(address, (first & 0x7FFFF000000) | (first & 0x3FFF) | data << 43 |
                                            static_cast<std::uint64_t>(height - lines) << 14);
  return next;
}

void ObjectProcessor::plot(const Bitmap& object, int x, std::uint32_t pixel) {
  if (object.transparent && pixel == 0)
    return;
  if (object.depth == 5) {
    if (x >= 0 && x < kLineWords / 2) {
      const auto at = static_cast<std::size_t>(x) * 2;
      back()[at] = static_cast<std::uint16_t>(pixel >> 16);
      back()[at + 1] = static_cast<std::uint16_t>(pixel & 0xFFFF);
    }
    return;
  }
  if (x < 0 || x >= kLineWords)
    return;
  const std::uint16_t colour =
      object.depth == 4 ? static_cast<std::uint16_t>(pixel) : colours_[object.colour_base | pixel];
  std::uint16_t& to = back()[static_cast<std::size_t>(x)];
  to = object.adds ? add_pixel(to, colour) : colour;
}

namespace {

std::uint32_t pixel_of(std::uint64_t phrase, int index, int depth) {
  const int bits = 1 << depth;
  return static_cast<std::uint32_t>(phrase >> (64 - bits - index * bits) & ((std::uint64_t{1} << bits) - 1));
}

} // namespace

void ObjectProcessor::draw(const Bitmap& object, int& ticks) {
  const int per_phrase = object.per_phrase();
  const int right = object.depth == 5 ? kLineWords / 2 : kLineWords;
  int x = object.x;
  std::uint32_t at = object.data;
  for (int pixel = object.first; pixel < object.count; at += object.pitch) {
    const auto phrase = memory_.read<std::uint64_t>(at);
    int drawn = 0;
    do {
      plot(object, x, pixel_of(phrase, pixel & (per_phrase - 1), object.depth));
      x += object.step;
      ++drawn;
    } while ((++pixel & (per_phrase - 1)) != 0);
    // Two pixels a tick go into the line, one if they are added; a phrase takes three to come.
    ticks += std::max(phrase_ticks(at, 3), object.adds || object.depth == 5 ? drawn : (drawn + 1) / 2);
    if (object.step > 0 ? x >= right : x < 0)
      break; // nothing more can be seen
  }
}

void ObjectProcessor::draw_scaled(const Bitmap& object, unsigned scale, int& ticks) {
  if (scale == 0)
    return;
  const int per_phrase = object.per_phrase();
  const int right = object.depth == 5 ? kLineWords / 2 : kLineWords;
  const auto size = static_cast<int>(scale);
  int x = object.x;
  int left = size;
  int loaded = -1;
  std::uint64_t phrase = 0;
  for (int pixel = object.first; pixel < object.count;) {
    if (const int wanted = pixel / per_phrase; wanted != loaded) {
      const std::uint32_t at = object.data + static_cast<std::uint32_t>(wanted) * object.pitch;
      phrase = memory_.read<std::uint64_t>(at);
      loaded = wanted;
      ticks += phrase_ticks(at, 0);
    }
    const std::uint32_t value = pixel_of(phrase, pixel & (per_phrase - 1), object.depth);
    for (; left > 0; left -= 0x20) {
      plot(object, x, value);
      x += object.step;
      ++ticks;
    }
    if (object.step > 0 ? x >= right : x < 0)
      break;
    while (left <= 0) {
      left += size;
      ++pixel;
    }
  }
}

void ObjectProcessor::sync_state(emu::StateArchive& archive) {
  archive.section("jaguar_objects", 1, [&] {
    archive.sync_array("line_a", std::span(lines_[0]));
    archive.sync_array("line_b", std::span(lines_[1]));
    archive.sync_array("colours", std::span(colours_));
    archive.sync("object", object_);
    archive.sync("list", list_);
    archive.sync("pointer", pointer_);
    archive.sync("line", line_);
    archive.sync("left", left_);
    archive.sync("front", front_);
    archive.sync("second_half", second_half_);
    archive.sync("interlaced", interlaced_);
    archive.sync("flag", flag_);
    archive.sync("waiting", waiting_);
  });
}

} // namespace vitrine::cores::jaguar
