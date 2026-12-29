// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2010 Underground Software
// Derived from: Virtual Jaguar @ 96f7edcc74 src/tom/blitter.c (James Hammons)
// Modifications: Copyright (C) 2026 Vitrine contributors

// What it does follows the chip's logic as Virtual Jaguar has it; where measurements on consoles say something else
// (what goes into the pixels that a comparison leaves out, clipping, shading without a read of the target), they are
// followed: Budfolk's Atari Jaguar Almanac. The costs are from there too. See docs/jaguar.md.
//
// A phrase has its leftmost pixel in the highest bits. Four "lanes" of 16 bits are numbered from the lowest.

#include "cores/jaguar/blitter.h"

#include "cores/jaguar/board.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace vitrine::cores::jaguar {
namespace {

constexpr int kStartTicks = 6;
constexpr int kRowTicks = 1;
constexpr std::uint32_t kStatusIdle = 0x805;
constexpr std::uint32_t kStatusStopped = 0x807;

using Lanes = std::array<std::uint16_t, 4>;

constexpr Lanes split(std::uint64_t value) {
  Lanes lanes{};
  for (std::size_t i = 0; i < 4; ++i)
    lanes[i] = static_cast<std::uint16_t>(value >> 16 * i & 0xFFFF);
  return lanes;
}
constexpr std::uint64_t join(const Lanes& lanes) {
  std::uint64_t value = 0;
  for (std::size_t i = 0; i < 4; ++i)
    value |= static_cast<std::uint64_t>(lanes[i]) << 16 * i;
  return value;
}
constexpr std::uint64_t in_all_lanes(std::uint32_t value) { return (value & 0xFFFF) * 0x0001000100010001ULL; }

// Four adders of 16 bits. `Bytes`: the low byte is limited to 0-255 as a signed step's sum and the two upper nibbles
// (cyan and red) are apart; `Words`: all 16 bits are limited; `Plain`: neither.
enum class Adder { Plain, Words, Bytes };

std::uint64_t add_lanes(std::uint64_t left, std::uint64_t right, Adder kind, std::array<std::uint8_t, 4>& carry) {
  const Lanes a = split(left);
  const Lanes b = split(right);
  Lanes sum{};
  for (std::size_t i = 0; i < 4; ++i) {
    if (kind == Adder::Bytes) {
      const unsigned low = (a[i] & 0xFFU) + (b[i] & 0xFFU) + carry[i];
      const bool over = low > 0xFF;
      const unsigned limited = over != ((b[i] & 0x80) != 0) ? (over ? 0xFFU : 0U) : low & 0xFF;
      const unsigned red = ((a[i] & 0xF00U) + (b[i] & 0xF00U)) & 0xF00;
      const unsigned cyan = ((a[i] & 0xF000U) + (b[i] & 0xF000U)) & 0xF000;
      sum[i] = static_cast<std::uint16_t>(cyan | red | limited);
      carry[i] = 0;
    } else {
      const unsigned all = static_cast<unsigned>(a[i]) + b[i] + carry[i];
      const bool over = all > 0xFFFF;
      const bool limited = kind == Adder::Words && over != ((b[i] & 0x8000) != 0);
      sum[i] = static_cast<std::uint16_t>(limited ? (over ? 0xFFFF : 0) : all & 0xFFFF);
      carry[i] = over ? 1 : 0;
    }
  }
  return join(sum);
}

std::uint64_t logic(std::uint64_t source, std::uint64_t target, std::uint32_t minterms) {
  std::uint64_t result = 0;
  if ((minterms & 1) != 0)
    result |= ~source & ~target;
  if ((minterms & 2) != 0)
    result |= ~source & target;
  if ((minterms & 4) != 0)
    result |= source & ~target;
  if ((minterms & 8) != 0)
    result |= source & target;
  return result;
}

// Which bytes are equal, bit 0 for the lowest.
unsigned equal_bytes(std::uint64_t a, std::uint64_t b) {
  const std::uint64_t different = a ^ b;
  unsigned result = 0;
  for (int i = 0; i < 8; ++i)
    result |= (different >> 8 * i & 0xFF) == 0 ? 1U << i : 0U;
  return result;
}

// Which bytes the Z comparator keeps back, two for each lane.
unsigned z_bytes(std::uint64_t source, std::uint64_t target, std::uint32_t mode) {
  if (mode == 0)
    return 0;
  const Lanes a = split(source);
  const Lanes b = split(target);
  unsigned result = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    const std::uint32_t outcome = a[i] < b[i] ? 1U : a[i] == b[i] ? 2U : 4U;
    if ((mode & outcome) != 0)
      result |= 3U << 2 * i;
  }
  return result;
}

// The bits from `first` up to `end`, counted from the left.
constexpr std::uint64_t bits_between(int first, int end) {
  if (first >= end)
    return 0;
  const std::uint64_t from = ~std::uint64_t{0} >> first;
  return end >= 64 ? from : from & ~(~std::uint64_t{0} >> end);
}
constexpr std::uint64_t whole_bytes(unsigned which) {
  std::uint64_t mask = 0;
  for (int i = 0; i < 8; ++i)
    mask |= (which >> i & 1) != 0 ? std::uint64_t{0xFF} << 8 * i : 0;
  return mask;
}

constexpr std::uint32_t with_x(std::uint32_t pair, std::uint32_t x) { return (pair & 0xFFFF0000) | (x & 0xFFFF); }

} // namespace

void Blitter::reset() {
  busy_ = stopped_ = stop_enabled_ = row_begins_ = false;
  command_ = 0;
  pixels_left_ = rows_left_ = 0;
}

std::uint32_t Blitter::read(std::uint32_t offset) const {
  const auto pair = [](const Pointer& pointer) { return static_cast<std::uint32_t>(pointer.y) << 16 | pointer.x; };
  switch (offset & 0xFC) {
  case 0x04: // one register off, a fault of the chip that is known
  case 0x0C:
    return pair(a1_);
  case 0x18:
    return a1_fraction_;
  case 0x2C:
  case 0x30:
    return pair(a2_);
  case 0x38:
    return static_cast<std::uint32_t>(pixels_left_) << 16 | (!busy_     ? kStatusIdle
                                                             : stopped_ ? kStatusStopped
                                                                        : 0x1000U);
  default:
    return 0;
  }
}

void Blitter::write(std::uint32_t offset, std::uint32_t value, std::int64_t time) {
  const auto set_pair = [value](Pointer& pointer) {
    pointer.x = static_cast<std::uint16_t>(value & 0xFFFF);
    pointer.y = static_cast<std::uint16_t>(value >> 16);
  };
  const auto high = [value](std::uint64_t& to) { to = (to & 0xFFFFFFFF) | static_cast<std::uint64_t>(value) << 32; };
  const auto low = [value](std::uint64_t& to) { to = (to & 0xFFFFFFFF00000000) | value; };
  const auto lane = [](std::uint64_t& to, int index, std::uint64_t mask, std::uint64_t bits) {
    to = (to & ~(mask << 16 * index)) | bits << 16 * index;
  };
  switch (offset & 0xFC) {
  case 0x00:
    a1_.base = value & 0xFFFFF8;
    break;
  case 0x04:
    a1_.flags = value;
    break;
  case 0x08:
    a1_window_ = value & 0x7FFF7FFF;
    break;
  case 0x0C:
    set_pair(a1_);
    break;
  case 0x10:
    a1_step_ = value;
    break;
  case 0x14:
    a1_step_fraction_ = value;
    break;
  case 0x18:
    a1_fraction_ = value;
    break;
  case 0x1C:
    a1_increment_ = value;
    break;
  case 0x20:
    a1_increment_fraction_ = value;
    break;
  case 0x24:
    a2_.base = value & 0xFFFFF8;
    break;
  case 0x28:
    a2_.flags = value;
    break;
  case 0x2C:
    a2_mask_ = value;
    break;
  case 0x30:
    set_pair(a2_);
    break;
  case 0x34:
    a2_step_ = value;
    break;
  case 0x38:
    if (!busy_) {
      time_ = std::max(time_, time);
      start(value);
    }
    break;
  case 0x3C:
    counts_ = value;
    break;
  case 0x40:
    high(source_data_);
    break;
  case 0x44:
    low(source_data_);
    break;
  case 0x48:
    high(target_data_);
    break;
  case 0x4C:
    low(target_data_);
    break;
  case 0x50:
    high(target_z_);
    break;
  case 0x54:
    low(target_z_);
    break;
  case 0x58:
    high(source_z1_);
    break;
  case 0x5C:
    low(source_z1_);
    break;
  case 0x60:
    high(source_z2_);
    break;
  case 0x64:
    low(source_z2_);
    break;
  case 0x68:
    high(pattern_);
    break;
  case 0x6C:
    low(pattern_);
    break;
  case 0x70:
    intensity_step_ = value;
    break;
  case 0x74:
    z_step_ = value;
    break;
  case 0x78:
    stop_enabled_ = (value & 4) != 0;
    if (stopped_ && (value & 3) != 0) {
      stopped_ = false;
      time_ = std::max(time_, time);
      if ((value & 2) != 0 || rows_left_ == 0)
        finish();
    }
    break;
  case 0x7C: // the same data as the four pixels' intensities, the third first
  case 0x80:
  case 0x84:
  case 0x88: {
    const int index = static_cast<int>(3 - ((offset & 0xFC) - 0x7C) / 4);
    lane(pattern_, index, 0xFF, value >> 16 & 0xFF);
    lane(source_data_, index, 0xFFFF, value & 0xFFFF);
    break;
  }
  case 0x8C: // and as their depths
  case 0x90:
  case 0x94:
  case 0x98: {
    const int index = static_cast<int>(3 - ((offset & 0xFC) - 0x8C) / 4);
    lane(source_z1_, index, 0xFFFF, value >> 16);
    lane(source_z2_, index, 0xFFFF, value & 0xFFFF);
    break;
  }
  default:
    break;
  }
}

void Blitter::start(std::uint32_t command) {
  if ((command & 0x80) != 0)
    return; // for the chip's makers: nothing starts
  command_ = command;
  busy_ = true;
  stopped_ = false;
  phrases_ = target().step() == 0;
  rows_left_ = static_cast<std::uint16_t>(counts_ >> 16);
  pixels_left_ = static_cast<std::uint16_t>(counts_ & 0xFFFF);
  source_ = source_data_;
  source_before_ = 0;
  row_begins_ = true;
  time_ += kStartTicks;
}

int Blitter::run(std::int64_t end) {
  int used = 0;
  while (busy_ && !stopped_ && time_ < end) {
    const int ticks = step();
    time_ += ticks;
    used += ticks;
  }
  return used;
}

// ---- addresses ----

Blitter::Place Blitter::place(const Pointer& pointer, bool z) const {
  std::uint32_t x = pointer.x;
  std::uint32_t y = pointer.y;
  if (&pointer == &a2_ && (pointer.flags & 0x8000) != 0) {
    x &= a2_mask_ & 0xFFFF;
    y &= a2_mask_ >> 16;
  }
  // The width is a floating number of three bits, the highest left out. Only twelve bits of Y count.
  y &= 0xFFF;
  const std::uint32_t width = pointer.flags >> 9 & 0x3F;
  const std::uint32_t row = y * (4 + (width & 3)) << (width >> 2) >> 2;
  const std::uint32_t bit = (row + x) << pointer.size();
  // Pitch: how many phrases there are from one with pixels to the next.
  static constexpr std::array<std::uint32_t, 4> kPitches{1, 2, 4, 3};
  const std::uint32_t phrase =
      (bit >> 6) * kPitches[pointer.flags & 3] + (z ? pointer.flags >> 6 & 3 : 0U) + (pointer.base >> 3);
  return {(phrase << 3 | (bit >> 3 & 7)) & 0xFFFFFF, static_cast<int>(bit & 7)};
}

void Blitter::advance(Pointer& pointer) {
  const bool first = &pointer == &a1_;
  const std::uint32_t flags = pointer.flags;
  // The second pointer's own bit for this is not connected: the first's is for both.
  const bool steps_y = (a1_.flags & 0x40000) != 0;
  const bool up = steps_y && (flags & 0x100000) != 0;
  int x = pointer.x;
  int y = pointer.y;
  switch (pointer.step()) {
  case 0: { // to the next phrase's beginning
    const int count = 64 >> std::min(pointer.size(), 6);
    x = (x + count) & ~(count - 1);
    break;
  }
  case 1:
    x += (flags & 0x80000) != 0 ? -1 : 1;
    break;
  case 2:
    break;
  default: {
    if (!first) { // it has no increment, and what the adder gets is the first's step
      x += static_cast<int>(a1_step_ & 0xFFFF);
      y += static_cast<int>(a1_step_ >> 16);
      break;
    }
    const std::uint32_t fraction_x = (a1_fraction_ & 0xFFFF) + (a1_increment_fraction_ & 0xFFFF);
    const std::uint32_t fraction_y = (a1_fraction_ >> 16) + (a1_increment_fraction_ >> 16);
    a1_fraction_ = with_x(fraction_y << 16, fraction_x);
    x += static_cast<int>((a1_increment_ & 0xFFFF) + (fraction_x >> 16));
    y += static_cast<int>((a1_increment_ >> 16) + (fraction_y >> 16));
    break;
  }
  }
  if (pointer.step() != 3 && steps_y)
    y += up ? -1 : 1;
  pointer.x = static_cast<std::uint16_t>(x & 0xFFFF);
  pointer.y = static_cast<std::uint16_t>(y & 0xFFFF);
}

bool Blitter::clipped(const Pointer& a1) const {
  return (a1.x & 0x8000) != 0 || (a1.y & 0x8000) != 0 || a1.x >= (a1_window_ & 0xFFFF) || a1.y >= a1_window_ >> 16;
}

// ---- one step ----

// In pixel mode what is read ends up in the lowest bits.
std::uint64_t Blitter::fetch(const Place& at, bool font, int& ticks) {
  if (phrases_ && !font) {
    ticks += board_.blit_ticks(at.address, 8, false);
    return board_.blit_read(at.address & ~7U, 8);
  }
  if (phrases_) { // a font's bits: the byte at the pointer goes into the highest
    ticks += board_.blit_ticks(at.address, 1, false);
    return board_.blit_read(at.address, 1) << 56;
  }
  const int bytes = font ? 1 : std::max(1, 1 << std::min(target().size(), 5) >> 3);
  ticks += board_.blit_ticks(at.address, bytes, false);
  return board_.blit_read(at.address, bytes);
}

int Blitter::read_source(bool with_z) {
  int ticks = 0;
  source_before_ = source_;
  source_ = fetch(place(source(), false), has(kBitCompare), ticks);
  ++ticks; // for the way through the shifter
  if (with_z) {
    source_z2_ = source_z1_;
    source_z1_ = fetch(place(source(), true), false, ticks);
  }
  advance(source());
  return ticks;
}

int Blitter::step() {
  int ticks = 0;
  if (row_begins_) {
    row_begins_ = false;
    pixels_left_ = static_cast<std::uint16_t>(counts_ & 0xFFFF);
    // How far apart in their phrases the two are.
    const int size = target().size();
    const int apart = ((target().x - source().x) << size) & 0x3F;
    const int in_phrase = target().x & (size == 3 ? 7 : size == 4 ? 3 : size == 5 ? 1 : 0);
    shift_ = phrases_ && has(kBitCompare) ? in_phrase : has(kSource) ? apart & 7 : 0;
    if (has(kSource) && phrases_)
      shift_ |= apart & 0x38;
    if (has(kSourceExtra))
      ticks += read_source(has(kSourceZ));
  }
  if (has(kSource))
    ticks += read_source(has(kSourceZ));
  if (has(kTarget))
    target_data_ = fetch(place(target(), false), false, ticks);
  if (has(kTargetZ))
    target_z_ = fetch(place(target(), true), false, ticks);
  return ticks + write_pixels();
}

int Blitter::write_pixels() {
  int ticks = 0;
  const Pointer& to = target();
  const int size = std::min(to.size(), 5);
  const int per_phrase = 64 >> size;
  const int in_phrase = to.x & (per_phrase - 1);
  const Place at = place(to, false);

  // Below 8 bits a phrase counts for nothing, and such a blit never ends.
  const int count = !phrases_ ? 1 : size < 3 ? to.x & 1 : per_phrase - in_phrase;
  const std::uint16_t before = pixels_left_;
  pixels_left_ = static_cast<std::uint16_t>(pixels_left_ - count);
  const bool last = pixels_left_ == 0 || ((pixels_left_ & 0x8000) != 0 && (before & 0x8000) == 0);

  // ---- which bits of the phrase are meant ----
  std::uint64_t span = 0;
  if (phrases_) {
    int end = 64;
    // The window's right edge, for which the target's X is looked at even if it isn't the first pointer's.
    const std::uint32_t window = a1_window_ & 0xFFFF;
    if (has(kClip) &&
        (to.x & 0x7FFFU) / static_cast<unsigned>(per_phrase) == window / static_cast<unsigned>(per_phrase))
      if (const int edge = static_cast<int>(window & static_cast<unsigned>(per_phrase - 1)); edge != 0)
        end = edge << size;
    if (last)
      if (const int rest = pixels_left_ & (per_phrase - 1); rest != 0)
        end = std::min(end, rest << size);
    span = bits_between(in_phrase << size, end);
  } else {
    span = size >= 3 ? (std::uint64_t{1} << (1 << size)) - 1 : bits_between(56 + at.bit, 56 + at.bit + (1 << size));
  }

  // ---- the data ----
  std::uint64_t source = source_;
  if (shift_ != 0) {
    source = phrases_ ? source_before_ << (64 - shift_) | source_ >> shift_
                      : (source_before_ & 0xFF) << (8 - shift_) | (source_ & 0xFF) >> shift_;
  }
  const int z_shift = shift_ & 0x30;
  std::uint64_t source_z = z_shift == 0 ? source_z1_ : source_z2_ << (64 - z_shift) | source_z1_ >> z_shift;
  std::array<std::uint8_t, 4> carry{};
  if (has(kGouraudZ)) {
    source_z2_ = add_lanes(source_z2_, in_all_lanes(z_step_), Adder::Plain, carry);
    source_z1_ = add_lanes(source_z1_, in_all_lanes(z_step_ >> 16), Adder::Words, carry);
    carry = {};
  }
  const std::uint64_t unshaded = source;
  const Adder adder = has(kCarryToTop) ? Adder::Words : Adder::Bytes;
  if (has(kShadeSource)) {
    const bool own_step = has(kTarget) || has(kGouraudZ) || !phrases_;
    source =
        add_lanes(source, own_step ? in_all_lanes(intensity_step_ >> 16 & 0xFF) : target_data_, Adder::Bytes, carry);
    carry = {};
  }
  const std::uint64_t pattern = pattern_;
  if (has(kGouraud)) {
    source_ = add_lanes(source, in_all_lanes(intensity_step_), Adder::Plain, carry);
    pattern_ = add_lanes(pattern_, in_all_lanes(intensity_step_ >> 16), adder, carry);
    carry = {};
  }
  std::uint64_t data = 0;
  if (has(kAdd)) {
    data = has(kGouraud) ? pattern_ : add_lanes(target_data_, source, adder, carry);
  } else if (has(kPattern)) {
    data = pattern;
  } else {
    data = logic(source, target_data_, command_ >> 21 & 0xF);
  }

  // ---- what the comparisons keep back ----
  const std::uint64_t compared = has(kCompareTarget) ? target_data_ : phrases_ ? source : unshaded;
  const unsigned equal = has(kDataCompare) ? equal_bytes(pattern, compared) : 0;
  const unsigned behind = z_bytes(source_z, target_z_, command_ >> 18 & 7);
  unsigned kept = 0;
  bool inhibited = false;
  if (phrases_) {
    if (size == 4) {
      const unsigned pairs = equal & equal >> 1 & 0x55;
      kept = pairs | pairs << 1 | behind;
    } else {
      kept = equal;
    }
    if (has(kBitCompare))
      kept |= static_cast<unsigned>(~source >> 56 & 0xFF);
  } else {
    inhibited = (has(kBitCompare) && (source >> (pixels_left_ & 7) & 1) == 0) || (size == 3 && (equal & 1) != 0) ||
                (size == 4 && ((equal & 3) == 3 || (behind & 1) != 0));
  }
  bool outside = false;
  if (has(kClip)) {
    // A copy to the first pointer is judged by where the next pixel would go.
    Pointer checked = a1_;
    if (!has(kTargetA2) && has(kSource)) {
      const std::uint32_t fraction = a1_fraction_;
      advance(a1_);
      std::swap(checked, a1_);
      a1_fraction_ = fraction;
    }
    outside = clipped(checked);
  }

  // ---- the writes ----
  if (phrases_) {
    const std::uint64_t written = span & ~whole_bytes(kept);
    if (!outside) {
      board_.blit_write_phrase(at.address & ~7U, (data & written) | (target_data_ & ~written), span);
      ticks += board_.blit_ticks(at.address, 8, true);
    }
    if (has(kWriteZ) && !outside) {
      const Place z = place(to, true);
      board_.blit_write_phrase(z.address & ~7U, (source_z & written) | (target_z_ & ~written), span);
      ticks += board_.blit_ticks(z.address, 8, true);
    }
  } else {
    const bool written = !(inhibited || outside);
    if (written || has(kBackground)) {
      std::uint64_t value = written ? data : target_data_;
      const int bytes = std::max(1, 1 << size >> 3);
      if (size < 3) {
        const std::uint64_t rest = has(kTarget) || has(kBackground) ? target_data_ : board_.blit_read(at.address, 1);
        value = (value & span) | (rest & 0xFF & ~span);
      }
      board_.blit_write(at.address, bytes, static_cast<std::uint32_t>(value & 0xFFFFFFFF));
      ticks += board_.blit_ticks(at.address, bytes, true);
    }
    if (has(kWriteZ) && written && size == 4) {
      const Place z = place(to, true);
      board_.blit_write(z.address, 2, static_cast<std::uint32_t>(source_z & 0xFFFF));
      ticks += board_.blit_ticks(z.address, 2, true);
    }
    ticks += (has(kDataCompare) ? 1 : 0) + (has(kShadeSource) ? 1 : 0);
    stopped_ = stop_enabled_ && inhibited && !has(kBackground);
  }
  advance(target());
  if (last)
    end_row();
  return std::max(ticks, 1);
}

void Blitter::close_row() {
  if (has(kStepA1Fraction)) {
    const std::uint32_t x = (a1_fraction_ & 0xFFFF) + (a1_step_fraction_ & 0xFFFF);
    const std::uint32_t y = (a1_fraction_ >> 16) + (a1_step_fraction_ >> 16);
    a1_fraction_ = with_x(y << 16, x);
    a1_.x = static_cast<std::uint16_t>((a1_.x + (x >> 16)) & 0xFFFF);
    a1_.y = static_cast<std::uint16_t>((a1_.y + (y >> 16)) & 0xFFFF);
  }
  if (has(kStepA1Fraction | kStepA1)) {
    a1_.x = static_cast<std::uint16_t>((a1_.x + (a1_step_ & 0xFFFF)) & 0xFFFF);
    a1_.y = static_cast<std::uint16_t>((a1_.y + (a1_step_ >> 16)) & 0xFFFF);
  }
  if (has(kStepA2)) {
    a2_.x = static_cast<std::uint16_t>((a2_.x + (a2_step_ & 0xFFFF)) & 0xFFFF);
    a2_.y = static_cast<std::uint16_t>((a2_.y + (a2_step_ >> 16)) & 0xFFFF);
  }
}

void Blitter::end_row() {
  close_row();
  time_ += kRowTicks;
  row_begins_ = true;
  --rows_left_;
  if (rows_left_ == 0 && !stopped_)
    finish();
}

void Blitter::finish() {
  busy_ = stopped_ = false;
  if (has(kGouraud) || phrases_)
    source_data_ = source_;
  board_.blitter_done();
}

void Blitter::Pointer::sync(emu::StateArchive& archive) {
  archive.sync("base", base);
  archive.sync("flags", flags);
  archive.sync("x", x);
  archive.sync("y", y);
}

void Blitter::sync_state(emu::StateArchive& archive) {
  archive.section("jaguar_blitter", 1, [&] {
    a1_.sync(archive);
    a2_.sync(archive);
    archive.sync("a1_fraction", a1_fraction_);
    archive.sync("a1_window", a1_window_);
    archive.sync("a1_step", a1_step_);
    archive.sync("a1_step_fraction", a1_step_fraction_);
    archive.sync("a1_increment", a1_increment_);
    archive.sync("a1_increment_fraction", a1_increment_fraction_);
    archive.sync("a2_mask", a2_mask_);
    archive.sync("a2_step", a2_step_);
    archive.sync("command", command_);
    archive.sync("counts", counts_);
    archive.sync("source_data", source_data_);
    archive.sync("target_data", target_data_);
    archive.sync("target_z", target_z_);
    archive.sync("source_z1", source_z1_);
    archive.sync("source_z2", source_z2_);
    archive.sync("pattern", pattern_);
    archive.sync("intensity_step", intensity_step_);
    archive.sync("z_step", z_step_);
    archive.sync("source", source_);
    archive.sync("source_before", source_before_);
    archive.sync("time", time_);
    archive.sync("pixels_left", pixels_left_);
    archive.sync("rows_left", rows_left_);
    archive.sync("shift", shift_);
    archive.sync("busy", busy_);
    archive.sync("phrases", phrases_);
    archive.sync("row_begins", row_begins_);
    archive.sync("stopped", stopped_);
    archive.sync("stop_enabled", stop_enabled_);
  });
}

} // namespace vitrine::cores::jaguar
