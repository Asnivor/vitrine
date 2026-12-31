// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/3do_madam.{h,cpp} (the registers, the packed form, left and right form,
// where a list is broken off), license BSD-3-Clause, copyright-holders Angelo Salese

#include "cores/threedo/cel_engine.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::threedo {

namespace {

// A control block's flags.
constexpr std::uint32_t kSkip = 1U << 31;
constexpr std::uint32_t kLast = 1U << 30;
constexpr std::uint32_t kNextAbsolute = 1U << 29;
constexpr std::uint32_t kSourceAbsolute = 1U << 28;
constexpr std::uint32_t kPaletteAbsolute = 1U << 27;
constexpr std::uint32_t kLoadSize = 1U << 26;
constexpr std::uint32_t kLoadPerspective = 1U << 25;
constexpr std::uint32_t kLoadPpmpc = 1U << 24;
constexpr std::uint32_t kLoadPalette = 1U << 23;
constexpr std::uint32_t kPreambleInBlock = 1U << 22;
constexpr std::uint32_t kLoadPosition = 1U << 21;
constexpr std::uint32_t kClockwise = 1U << 18;
constexpr std::uint32_t kCounterClockwise = 1U << 17;
constexpr std::uint32_t kEndIfTurned = 1U << 16;
constexpr std::uint32_t kMaria = 1U << 12;
constexpr std::uint32_t kExclusiveOr = 1U << 11;
constexpr std::uint32_t kUseAv = 1U << 10;
constexpr std::uint32_t kPacked = 1U << 9;
constexpr std::uint32_t kPalettePosition = 1U << 6;
constexpr std::uint32_t kBackground = 1U << 5;
constexpr std::uint32_t kNoBlack = 1U << 4;

constexpr std::array<int, 8> kPixelBits{1, 1, 2, 4, 6, 8, 16, 16};
constexpr std::array<int, 8> kPaletteWords{4, 4, 4, 8, 16, 16, 16, 16};

// A decoded pixel: bits 0 to 14 its colour, 15 which control half it takes, 16 to 24 a multiplier for each colour, 25
// bit 15 of the palette's word.
constexpr int kMultipliers = 16;
constexpr std::uint32_t kPositionBit = 1U << 25;

constexpr int sign(std::int32_t value) { return (value > 0) - (value < 0); }

// Pixels of a row of the frame buffer, whose rows go in pairs: a word has the upper one's pixel and the lower one's.
int pitch(std::uint32_t setting) {
  const int narrow =
      ((setting & 0x01) != 0 ? 32 : 0) + ((setting & 0x04) != 0 ? 256 : 0) + ((setting & 0x08) != 0 ? 1024 : 0);
  const int wide =
      ((setting & 0x10) != 0 ? 64 : 0) + ((setting & 0x20) != 0 ? 128 : 0) + ((setting & 0x40) != 0 ? 256 : 0);
  return narrow + wide;
}

std::uint32_t pixel_address(std::uint32_t base, int width, std::int32_t x, std::int32_t y) {
  return base + static_cast<std::uint32_t>((y >> 1) * width + x) * 4 + ((y & 1) != 0 ? 2 : 0);
}

} // namespace

// A row's data, from the top bit of its first byte on.
class CelEngine::Bits {
public:
  Bits(const Memory& memory, std::uint32_t address) : memory_(memory), address_(address) {}

  std::uint32_t take(int count) {
    while (have_ < count) {
      word_ = word_ << 16 | memory_.read_half(address_);
      address_ += 2;
      have_ += 16;
    }
    have_ -= count;
    return static_cast<std::uint32_t>(word_ >> have_) & ((1U << count) - 1);
  }
  // Past the last byte that was begun.
  [[nodiscard]] std::uint32_t position() const { return address_ - static_cast<std::uint32_t>(have_ / 8); }

private:
  const Memory& memory_;
  std::uint32_t address_;
  std::uint64_t word_ = 0;
  int have_ = 0;
};

void CelEngine::reset() {
  control = ppmpc = pitches = clip = read_base = write_base = 0;
  running_ = false;
}

void CelEngine::load_palette(Memory& memory, std::uint32_t from) {
  const int words = kPaletteWords[first_preamble_ & 7];
  const unsigned first = (flags_ & 0xF) * 2;
  for (int i = 0; i < words * 2; ++i) {
    set_palette(first + static_cast<unsigned>(i), memory.read_half(from + static_cast<std::uint32_t>(i) * 2));
  }
}

std::uint32_t CelEngine::decode(std::uint32_t pixel) const {
  const bool linear = (first_preamble_ & 0x10) != 0;
  std::uint32_t entry = 0;
  std::uint32_t half = 0;
  std::uint32_t multipliers = 0;
  switch (first_preamble_ & 7) {
  case 0:
    entry = palette_[0];
    break;
  case 1:
    entry = palette_[(flags_ & 0xF) << 1 | pixel];
    break;
  case 2:
    entry = palette_[(flags_ & 0xE) << 1 | pixel];
    break;
  case 3:
    entry = palette_[(flags_ & 0x8) << 1 | pixel];
    break;
  case 4:
    entry = palette_[pixel & 31];
    return (entry & 0x7FFF) | (pixel & 0x20) << 10 | ((entry & 0x8000) != 0 ? kPositionBit : 0);
  case 5:
    multipliers = (pixel >> 5) * 0111;
    if (!linear) {
      entry = palette_[pixel & 31];
      break;
    }
    if ((first_preamble_ & 8) != 0) { // the upper bits again below
      const std::uint32_t red = pixel >> 5;
      const std::uint32_t green = pixel >> 2 & 7;
      const std::uint32_t blue = pixel & 3;
      entry = (red << 2 | red >> 1) << 10 | (green << 2 | green >> 1) << 5 | blue << 3 | blue << 1 | blue >> 1;
    } else {
      entry = (pixel >> 5) << 12 | (pixel >> 2 & 7) << 7 | (pixel & 3) << 3;
    }
    break;
  default:
    multipliers = pixel >> 5 & 0x1FF;
    if (linear) {
      entry = pixel;
      break;
    }
    entry = palette_[pixel & 31];
    half = pixel & 0x8000;
    return (entry & 0x7FFF) | half | multipliers << kMultipliers | ((entry & 0x8000) != 0 ? kPositionBit : 0);
  }
  return entry | multipliers << kMultipliers | ((entry & 0x8000) != 0 ? kPositionBit : 0);
}

int CelEngine::unpack_row(Memory& memory, std::uint32_t row, int pixels) {
  const int bits = kPixelBits[first_preamble_ & 7];
  Bits data(memory, row);
  for (int i = 0; i < pixels; ++i) {
    pixels_[static_cast<std::size_t>(i)] = decode(data.take(bits));
  }
  return pixels * bits / 32 + 1;
}

// Packed: how far it is to the next row, then runs of pixels, each with two bits that say of what kind it is.
int CelEngine::unpack_packed_row(Memory& memory, std::uint32_t& row) {
  const int type = static_cast<int>(first_preamble_ & 7);
  const int bits = kPixelBits[static_cast<std::size_t>(type)];
  Bits data(memory, row);
  const std::uint32_t offset = type < 5 ? data.take(8) : data.take(16) & 0x3FF;
  const std::uint32_t next = row + (offset + 2) * 4;
  int pixels = 0;
  while (data.position() < next) {
    const std::uint32_t kind = data.take(2);
    const int count = std::min(static_cast<int>(data.take(6)) + 1, kMostPixels - pixels);
    if (kind == 0)
      break;
    const auto run = std::span(pixels_).subspan(static_cast<std::size_t>(pixels), static_cast<std::size_t>(count));
    if (kind == 1) {
      for (std::uint32_t& pixel : run)
        pixel = decode(data.take(bits));
    } else {
      std::ranges::fill(run, kind == 2 ? kTransparent : decode(data.take(bits)));
    }
    pixels += count;
  }
  row = next;
  return pixels;
}

struct CelEngine::Mixer {
  static constexpr std::array<int, 4> kShifts{4, 1, 2, 3};

  std::uint32_t half;
  bool use_av;
  bool exclusive_or;

  [[nodiscard]] bool uses_buffer() const { return (half & 0x8000) != 0 || (half >> 6 & 3) == 2; }

  // Most cels: the source by a factor from the cel or from the pixel, with nothing added.
  [[nodiscard]] bool only_multiplies() const { return (half & (use_av ? 0xC0FE : 0xC0C0)) == 0 && !exclusive_or; }

  // One of the three colours: the source's five bits, the frame buffer's, and the source's own multiplier.
  [[nodiscard]] int mix(int source, int buffer, int multiplier, std::uint32_t pixel) const {
    if (only_multiplies()) {
      const int by = (half >> 13 & 3) == 0 ? static_cast<int>(half >> 10 & 7) : multiplier;
      return std::min(source * (by + 1) >> kShifts[half >> 8 & 3] >> (half & 1), 31);
    }
    const int av = static_cast<int>(half >> 1 & 31);
    int factor = static_cast<int>(half >> 10 & 7);
    int shift = kShifts[half >> 8 & 3];
    switch (half >> 13 & 3) {
    case 1:
      factor = multiplier;
      break;
    case 2: // MAME @ db241df3f0 found both in the pixel; the patent has the same as 3
      factor = static_cast<int>(pixel & 7);
      shift = static_cast<int>(pixel >> 10 & 3);
      break;
    case 3:
      factor = source >> 2;
      break;
    default:
      break;
    }
    int left = ((half & 0x8000) != 0 ? buffer : source) * (factor + 1) >> shift;

    int right = 0;
    switch (half >> 6 & 3) {
    case 1:
      right = av;
      break;
    case 2:
      right = buffer;
      break;
    case 3:
      right = source;
      break;
    default:
      break;
    }
    const int math = use_av ? av : 0;
    right >>= math >> 3 == 3 ? source & 3 : math >> 3;
    if (exclusive_or) {
      right ^= left & 31;
      left = 0;
    }
    if ((math & 2) != 0 && (right & 16) != 0)
      right -= 32; // a number with a sign
    int sum = (math & 1) != 0 ? left - right : left + right;
    if ((half & 1) != 0)
      sum >>= 1;
    return (math & 4) != 0 ? sum & 31 : std::clamp(sum, 0, 31);
  }
};

void CelEngine::put(Memory& memory, std::int32_t from, std::int32_t to, std::int32_t y, std::uint32_t source,
                    bool vertical, bool horizontal) {
  if (from >= to)
    return;
  const std::uint32_t over = flags_ >> 7 & 3; // 2 and 3 choose the half for all pixels
  const bool upper = over >= 2 ? over == 3 : (source & 0x8000) != 0;
  const Mixer mixer{(upper ? ppmpc >> 16 : ppmpc) & 0xFFFF, (flags_ & kUseAv) != 0, (flags_ & kExclusiveOr) != 0};

  // Blue's lowest bit is chosen before the sum, as a frame buffer may keep something else in it.
  const auto low_bit = [](std::uint32_t colour, std::uint32_t choice) {
    switch (choice) {
    case 1:
      return colour & 1;
    case 2:
      return colour >> 4 & 1;
    case 3:
      return colour >> 5 & 1;
    default:
      return 0U;
    }
  };
  const std::uint32_t choice = (flags_ & kPacked) != 0 ? control >> 20 & 3 : second_preamble_ >> 12 & 3;
  const auto field = [](std::uint32_t colour, int at) { return static_cast<int>(colour >> at & 31); };
  const int source_blue = (field(source, 0) & 30) | static_cast<int>(low_bit(source, choice));
  const std::uint32_t low = control >> 28 & 3;
  const std::uint32_t high = control >> 30;

  const auto colour = [&](std::uint32_t buffer) {
    const int buffer_blue = (field(buffer, 0) & 30) | static_cast<int>(low_bit(buffer, control >> 22 & 3));
    int red = mixer.mix(field(source, 10), field(buffer, 10), static_cast<int>(source >> 22 & 7), source);
    const int green = mixer.mix(field(source, 5), field(buffer, 5), static_cast<int>(source >> 19 & 7), source);
    int blue = mixer.mix(source_blue, buffer_blue, static_cast<int>(source >> 16 & 7), source);
    if (red == 0 && green == 0 && (blue & (low == 2 ? 31 : 30)) == 0 && (flags_ & kNoBlack) == 0) {
      red = 1; // black itself stands for the background
    }
    if (low != 2)
      blue = (blue & 30) | (low == 1 || (low == 3 && horizontal) ? 1 : 0);
    const bool top = high == 1 || (high == 3 && vertical);
    return static_cast<std::uint16_t>((top ? 0x8000 : 0) | red << 10 | green << 5 | blue);
  };

  std::uint32_t target = pixel_address(write_base, pitch(pitches >> 8), from, y);
  if (!mixer.uses_buffer()) { // then they are all alike
    const std::uint16_t value = colour(0);
    for (; from < to; ++from, target += 4)
      memory.write_half(target, value);
    return;
  }
  std::uint32_t under = pixel_address(read_base, pitch(pitches), from, y);
  for (; from < to; ++from, target += 4, under += 4) {
    const std::uint32_t buffer = memory.read_half(under);
    if ((control & 1U << 24) != 0) {
      vertical = (buffer & 0x8000) != 0;
      horizontal = (buffer & 1) != 0;
    }
    memory.write_half(target, colour(buffer));
  }
}

// Draws the pixels of one row from its beginning, in 1/2^20 of a pixel; `dx` and `dy` lead to the next row's. False
// ends the cel.
bool CelEngine::draw_row(Memory& memory, int pixels, std::int64_t x, std::int64_t y, std::int64_t dx, std::int64_t dy) {
  const auto column = static_cast<std::int32_t>(clip & 0x7FF);
  const auto last_row = static_cast<std::int32_t>(clip >> 16 & 0x7FF);
  const bool background = (flags_ & kBackground) != 0;
  const bool from_palette = (flags_ & kPalettePosition) != 0;
  const bool swap = (control & 1U << 27) != 0 && ((flags_ & kPacked) != 0 || (second_preamble_ & 0x4000) == 0);
  const auto whole = [](std::int64_t value) { return static_cast<std::int32_t>(value >> 20); };

  std::int64_t below_x = x + dx;
  std::int64_t below_y = y + dy;
  const std::int64_t below_dx = std::int64_t{dx_} + ddx_;
  const std::int64_t below_dy = std::int64_t{dy_} + ddy_;
  for (int i = static_cast<int>(first_preamble_ >> 24 & 15); i < pixels; ++i) {
    const std::uint32_t source = pixels_[static_cast<std::size_t>(i)];
    const Point a0{whole(x), whole(y)};
    const Point a3{whole(below_x), whole(below_y)};
    const bool lower = (y >> 19 & 1) != 0; // where in its pixel it begins
    const bool further = (x >> 19 & 1) != 0;
    x += dx_;
    y += dy_;
    below_x += below_dx;
    below_y += below_dy;
    const Point a1{whole(x), whole(y)};
    const Point a2{whole(below_x), whole(below_y)};
    if ((source & kTransparent) != 0 || ((source & 0x7FFF) == 0 && !background))
      continue;

    bool vertical = from_palette ? (source & kPositionBit) != 0 : lower;
    bool horizontal = from_palette ? (source & 1) != 0 : further;
    if (swap)
      std::swap(vertical, horizontal);

    bool goes_on = true;
    const auto paint = [&](const Span& span) {
      if ((flags_ & (span.clockwise ? kClockwise : kCounterClockwise)) == 0) {
        goes_on = !(first_pixel_ && (flags_ & kEndIfTurned) != 0);
        return goes_on;
      }
      first_pixel_ = false;
      if (span.y < 0 || span.y > last_row)
        return true;
      const std::int32_t from = std::max(span.left, 0);
      const std::int32_t to = std::min(span.right, column + 1);
      put(memory, from, to, span.y, source, vertical, horizontal);
      painted_ += std::max(to - from, 0);
      return true;
    };

    if (a1 == Point{a0.x + 1, a0.y} && a2 == Point{a0.x + 1, a0.y + 1} && a3 == Point{a0.x, a0.y + 1}) {
      paint(Span{a0.y, a0.x, a0.x + 1, true}); // as large as it was
    } else if ((flags_ & kMaria) != 0) {
      // Only the directions from corner to corner count: one pixel, or none.
      const Point top{sign(a1.x - a0.x), sign(a1.y - a0.y)};
      const Point side{sign(a3.x - a0.x), sign(a3.y - a0.y)};
      const Point base{side.x + sign(a2.x - a3.x), side.y + sign(a2.y - a3.y)};
      const Corners unit{Point{}, top, base, side};
      const Corners real{a0, a1, a2, a3};
      int found = 0;
      Span one{};
      fill(unit, -4, 4, [&](const Span& span) {
        found += span.right - span.left;
        one = span;
        return found == 1;
      });
      if (found == 1) {
        const auto at_x = std::ranges::find(unit, one.left, &Point::x) - unit.begin();
        const auto at_y = std::ranges::find(unit, one.y, &Point::y) - unit.begin();
        const std::int32_t left = real[static_cast<std::size_t>(std::min<std::ptrdiff_t>(at_x, 3))].x;
        paint(Span{real[static_cast<std::size_t>(std::min<std::ptrdiff_t>(at_y, 3))].y, left, left + 1, one.clockwise});
      }
    } else {
      fill(Corners{a0, a1, a2, a3}, 0, last_row, paint);
    }
    if (!goes_on)
      return false;
  }
  return true;
}

int CelEngine::run_cel(Memory& memory) {
  std::uint32_t at = next_;
  int words = 6;
  const auto word = [&] {
    const std::uint32_t value = memory.read(at);
    at += 4;
    return value;
  };
  // A pointer, or how far it is from the word after it.
  const auto pointer = [&](bool absolute) {
    const std::uint32_t value = word();
    return (absolute ? value : value + at) & ~3U;
  };

  flags_ = word();
  next_ = pointer((flags_ & kNextAbsolute) != 0);
  std::uint32_t source = pointer((flags_ & kSourceAbsolute) != 0);
  const std::uint32_t palette_at = pointer((flags_ & kPaletteAbsolute) != 0);
  const auto x = static_cast<std::int32_t>(word());
  const auto y = static_cast<std::int32_t>(word());
  // A list also ends where it leads out of the memory.
  running_ = (flags_ & kLast) == 0 && next_ != 0 && next_ < 4 * Memory::kMegabyte;
  if ((flags_ & kSkip) != 0)
    return words;

  if ((flags_ & kLoadPosition) != 0) {
    x_ = x;
    y_ = y;
  }
  if ((flags_ & kLoadSize) != 0) {
    dx_ = static_cast<std::int32_t>(word());
    dy_ = static_cast<std::int32_t>(word());
    line_dx_ = static_cast<std::int32_t>(word());
    line_dy_ = static_cast<std::int32_t>(word());
    words += 4;
  }
  if ((flags_ & kLoadPerspective) != 0) {
    ddx_ = static_cast<std::int32_t>(word());
    ddy_ = static_cast<std::int32_t>(word());
    words += 2;
  }
  if ((flags_ & kLoadPpmpc) != 0) {
    ppmpc = word();
    ++words;
  }
  const bool packed = (flags_ & kPacked) != 0;
  std::uint32_t& preamble = (flags_ & kPreambleInBlock) != 0 ? at : source;
  first_preamble_ = memory.read(preamble);
  preamble += 4;
  if (!packed) {
    second_preamble_ = memory.read(preamble);
    preamble += 4;
  }
  words += 2;
  if ((flags_ & kLoadPalette) != 0) {
    load_palette(memory, palette_at);
    words += kPaletteWords[first_preamble_ & 7];
  }

  const int type = static_cast<int>(first_preamble_ & 7);
  const bool pairs = !packed && (second_preamble_ & 0x800) != 0; // two rows in a word, as in the frame buffer
  const int rows = (static_cast<int>(first_preamble_ >> 6 & 0x3FF) + 1) << (pairs ? 1 : 0);
  const int width = static_cast<int>(second_preamble_ & 0x7FF) + 1;
  const std::uint32_t offset = ((type >= 5 ? second_preamble_ >> 16 & 0x3FF : second_preamble_ >> 24) + 2) * 4;

  painted_ = 0;
  first_pixel_ = true;
  std::int64_t taken = 0; // source pixels
  std::int64_t row_x = std::int64_t{x_} * 16;
  std::int64_t row_y = std::int64_t{y_} * 16;
  const std::int32_t kept_dx = dx_;
  const std::int32_t kept_dy = dy_;
  for (int row = 0; row < rows; ++row) {
    int pixels = width;
    if (packed) {
      const std::uint32_t before = source;
      pixels = unpack_packed_row(memory, source);
      words += static_cast<int>((source - before) / 4);
    } else if (pairs) {
      const std::uint32_t line = source + static_cast<std::uint32_t>(row / 2) * offset + (row % 2 != 0 ? 2 : 0);
      for (int i = 0; i < pixels; ++i) {
        pixels_[static_cast<std::size_t>(i)] = decode(memory.read_half(line + static_cast<std::uint32_t>(i) * 4));
      }
      words += pixels / 2;
    } else {
      words += unpack_row(memory, source + static_cast<std::uint32_t>(row) * offset, pixels);
    }
    taken += pixels;
    if (!draw_row(memory, pixels, row_x, row_y, std::int64_t{line_dx_} * 16, std::int64_t{line_dy_} * 16))
      break;
    row_x += std::int64_t{line_dx_} * 16;
    row_y += std::int64_t{line_dy_} * 16;
    dx_ += ddx_;
    dy_ += ddy_;
  }
  dx_ = kept_dx;
  dy_ = kept_dy;

  // A pixel each 25 MHz clock through the processor, twice that where the frame buffer is read too.
  const auto reads = [](std::uint32_t half) { return (half & 0x8000) != 0 || (half >> 6 & 3) == 2; };
  const std::int64_t drawn = painted_ * (reads(ppmpc) || reads(ppmpc >> 16) ? 2 : 1);
  return words + static_cast<int>(std::max(taken, drawn) / 2);
}

void CelEngine::sync_state(emu::StateArchive& archive) {
  archive.section("cels", 1, [&] {
    archive.sync("control", control);
    archive.sync("ppmpc", ppmpc);
    archive.sync("pitches", pitches);
    archive.sync("clip", clip);
    archive.sync("read_base", read_base);
    archive.sync("write_base", write_base);
    archive.sync("next", next_);
    archive.sync("running", running_);
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("dx", dx_);
    archive.sync("dy", dy_);
    archive.sync("line_dx", line_dx_);
    archive.sync("line_dy", line_dy_);
    archive.sync("ddx", ddx_);
    archive.sync("ddy", ddy_);
    archive.sync("first_preamble", first_preamble_);
    archive.sync("second_preamble", second_preamble_);
    archive.sync_array("palette", std::span(palette_));
  });
}

} // namespace vitrine::cores::threedo
