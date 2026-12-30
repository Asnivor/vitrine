// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Angelo Salese, Carl
// Derived from: MAME @ db241df3f0 src/mame/nec/pc9821.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/pegc.h"

#include <algorithm>

namespace vitrine::cores::pc98 {
namespace {

constexpr std::uint32_t kDotMask = Pegc::kBytes - 1;

// The operation register.
constexpr int kSourceIsCpu = 0x0100;
constexpr int kBackwards = 0x0200;
constexpr int kOperandShift = 10;
constexpr int kRasterOperation = 0x1000;
constexpr int kLoadPattern = 0x2000;
constexpr int kPatternByDot = 0x8000;

// The bit of a word in memory that is a dot's: the first byte has the first eight, the leftmost on top.
constexpr int dot_bit(int dot) { return 1 << ((dot & 8) | (7 - (dot & 7))); }

} // namespace

void Pegc::reset() {
  std::ranges::fill(memory_, std::uint8_t{0});
  banks_.fill(0);
  registers_.fill(0);
  pattern_.fill(0);
  pattern_mask_ = 31;
  remaining_ = 0;
  waiting_dots_ = 0;
  first_read_ = true;
  first_write_ = true;
  held_ = false;
}

std::uint8_t* Pegc::window(std::uint32_t offset) {
  if (planes() || offset >= 2 * kWindowBytes) {
    return nullptr;
  }
  const std::uint32_t bank = banks_[offset / kWindowBytes];
  return &memory_[bank * kWindowBytes + offset % kWindowBytes];
}

std::uint8_t Pegc::read8(std::uint32_t offset) {
  if (offset >= 2 * kWindowBytes) {
    return 0xFF;
  }
  if (const std::uint8_t* byte = window(offset)) {
    return *byte;
  }
  return static_cast<std::uint8_t>(read_planes(offset & ~1U) >> ((offset & 1) * 8));
}

std::uint16_t Pegc::read16(std::uint32_t offset) {
  if (offset >= 2 * kWindowBytes) {
    return 0xFFFF;
  }
  if (const std::uint8_t* bytes = window(offset)) {
    return static_cast<std::uint16_t>(bytes[0] | bytes[1] << 8);
  }
  return read_planes(offset);
}

void Pegc::write8(std::uint32_t offset, std::uint8_t value) {
  if (offset >= 2 * kWindowBytes) {
    return;
  }
  if (std::uint8_t* byte = window(offset)) {
    *byte = value;
    return;
  }
  const int shift = (offset & 1) != 0 ? 8 : 0;
  write_planes(offset & ~1U, static_cast<std::uint16_t>(value << shift), static_cast<std::uint16_t>(0xFF << shift));
}

void Pegc::write16(std::uint32_t offset, std::uint16_t value) {
  if (offset >= 2 * kWindowBytes) {
    return;
  }
  if (std::uint8_t* bytes = window(offset)) {
    bytes[0] = static_cast<std::uint8_t>(value);
    bytes[1] = static_cast<std::uint8_t>(value >> 8);
    return;
  }
  write_planes(offset, value, 0xFFFF);
}

// ---- the planes ----

void Pegc::start_transfer() {
  remaining_ = ((registers_[kLength] | registers_[kLength + 1] << 8) & 0x0FFF) + 1;
  first_read_ = true;
  first_write_ = true;
  waiting_dots_ = 0;
}

void Pegc::push(std::uint8_t dot) {
  if (waiting_dots_ < static_cast<int>(waiting_.size())) {
    waiting_[static_cast<std::size_t>(waiting_dots_++)] = dot;
  }
}

std::uint16_t Pegc::read_planes(std::uint32_t offset) {
  const std::uint32_t start = offset * 8;
  const int operation = this->operation();
  const bool backwards = (operation & kBackwards) != 0;
  const auto dot_at = [&](int dot) {
    return (start + static_cast<std::uint32_t>(backwards ? kWordDots - 1 - dot : dot)) & kDotMask;
  };
  // Each bit says whether its dot is colour 1, in the planes that aren't kept.
  int same = 0;
  for (int dot = 0; dot < kWordDots; ++dot) {
    const std::uint32_t at = dot_at(dot);
    const int colour = memory_[at];
    if (((colour ^ registers_[kColour1]) & ~registers_[kPlanesKept] & 0xFF) == 0) {
      same |= 1 << dot;
    }
    if ((operation & kLoadPattern) != 0) {
      pattern_[at & pattern_mask_] = static_cast<std::uint8_t>(colour);
    }
  }
  if ((operation & kSourceIsCpu) == 0) {
    held_ = false;
    if (remaining_ == 0) {
      start_transfer();
    }
    for (int dot = first_read_ ? registers_[kSourceShift] & 0x1F : 0; dot < kWordDots; ++dot) {
      push(memory_[dot_at(dot)]);
    }
    first_read_ = false;
  }
  return static_cast<std::uint16_t>(same);
}

void Pegc::write_planes(std::uint32_t offset, std::uint16_t value, std::uint16_t lanes) {
  if (remaining_ == 0) {
    start_transfer();
  }
  const int operation = this->operation();
  const int skip = first_write_ ? registers_[kTargetShift] & 0x1F : 0;
  if ((operation & kSourceIsCpu) != 0) {
    held_ = false;
    for (int dot = first_read_ ? registers_[kSourceShift] & 0x1F : 0; dot < kWordDots; ++dot) {
      push((value & dot_bit(dot)) != 0 ? 0xFF : 0x00);
    }
    first_read_ = false;
  }
  const int count = std::clamp(kWordDots - skip, 0, remaining_);
  if (count > waiting_dots_) {
    // A whole word that isn't shifted can be written again without reading its source again.
    if (!held_ || remaining_ != kWordDots || skip != 0 || (registers_[kSourceShift] & 0x1F) != 0) {
      return;
    }
    waiting_dots_ = kWordDots;
  }

  const std::uint32_t start = offset * 8;
  const int written = (registers_[kDotsWritten] | registers_[kDotsWritten + 1] << 8) & lanes;
  const bool backwards = (operation & kBackwards) != 0;
  for (int i = 0; i < count; ++i) {
    const int dot = i + skip;
    if ((written & dot_bit(dot)) != 0) {
      const std::uint32_t at = (start + static_cast<std::uint32_t>(backwards ? kWordDots - 1 - dot : dot)) & kDotMask;
      memory_[at] = combine(waiting_[static_cast<std::size_t>(i)], at);
    }
  }
  remaining_ -= count;
  if (remaining_ == 0) {
    held_ = count == kWordDots && waiting_dots_ == kWordDots;
    first_read_ = true;
    first_write_ = true;
    waiting_dots_ = 0;
  } else {
    first_write_ = false;
    std::copy(waiting_.begin() + count, waiting_.begin() + waiting_dots_, waiting_.begin());
    waiting_dots_ -= count;
  }
}

// A dot as it will be, from the source's, the pattern or a colour, and what is there.
std::uint8_t Pegc::combine(std::uint8_t source, std::uint32_t at) const {
  const int target = memory_[at];
  const int kept = registers_[kPlanesKept];
  const int operation = this->operation();
  int result = source;
  if ((operation & kRasterOperation) != 0) {
    int with_ones = 0; // where the source is 1, and where it is 0
    int with_zeros = 0;
    switch (operation >> kOperandShift & 3) {
    case 0:
      with_ones = with_zeros = pattern_[at & pattern_mask_];
      break;
    case 1:
      with_ones = with_zeros = registers_[kColour2];
      break;
    case 2:
      with_ones = with_zeros = registers_[kColour1];
      break;
    default:
      with_ones = registers_[kColour1];
      with_zeros = registers_[kColour2];
      break;
    }
    result = 0;
    for (int term = 0; term < 8; ++term) {
      if ((operation >> term & 1) != 0) {
        const bool source_on = (term & 4) != 0;
        const int operand = source_on ? with_ones : with_zeros;
        result |= (source_on ? source : ~source) & ((term & 2) != 0 ? target : ~target) &
                  ((term & 1) != 0 ? operand : ~operand);
      }
    }
  }
  return static_cast<std::uint8_t>((target & kept) | (result & ~kept));
}

// ---- the registers ----

std::uint8_t Pegc::read_pattern(std::size_t offset) const {
  if ((operation() & kPatternByDot) != 0) {
    return offset % 4 == 0 ? pattern_[offset / 4] : std::uint8_t{0};
  }
  int value = 0;
  if (offset < 32) {
    for (std::size_t bit = 0; bit < 8; ++bit) {
      value |= (pattern_[offset % 4 * 8 + bit] >> (offset / 4) & 1) << bit;
    }
  }
  return static_cast<std::uint8_t>(value);
}

void Pegc::write_pattern(std::size_t offset, std::uint8_t value) {
  if ((operation() & kPatternByDot) != 0) {
    if (offset % 4 == 0) {
      pattern_[offset / 4] = value;
    }
    return;
  }
  if (offset >= 32) {
    return;
  }
  pattern_mask_ = offset % 4 >= 2 ? 31 : 15;
  const int plane = 1 << (offset / 4);
  for (std::size_t bit = 0; bit < 8; ++bit) {
    std::uint8_t& dot = pattern_[offset % 4 * 8 + bit];
    dot = static_cast<std::uint8_t>((value >> bit & 1) != 0 ? dot | plane : dot & ~plane);
  }
}

std::uint8_t Pegc::read_register(std::uint32_t offset) const {
  if (offset == 0x004 || offset == 0x006) {
    return banks_[(offset - 4) / 2];
  }
  if (offset < 0x100 || offset >= 0x100 + kPatternEnd) {
    return 0xFF;
  }
  const std::size_t reg = offset - 0x100;
  return reg >= kPattern ? read_pattern(reg - kPattern) : registers_[reg];
}

bool Pegc::write_register(std::uint32_t offset, std::uint8_t value) {
  if (offset == 0x004 || offset == 0x006) {
    banks_[(offset - 4) / 2] = value & 15;
    return true;
  }
  if (offset < 0x100 || offset >= 0x100 + kPatternEnd) {
    return false;
  }
  const std::size_t reg = offset - 0x100;
  if (reg >= kPattern) {
    write_pattern(reg - kPattern, value);
    return false;
  }
  registers_[reg] = value;
  return reg == kPlanes || reg == kLinear;
}

void Pegc::sync_state(emu::StateArchive& archive) {
  archive.section("pegc", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("banks", std::span(banks_));
    archive.sync_array("registers", std::span(registers_));
    archive.sync_array("pattern", std::span(pattern_));
    archive.sync("pattern_mask", pattern_mask_);
    archive.sync("remaining", remaining_);
    archive.sync_array("waiting", std::span(waiting_));
    archive.sync("waiting_dots", waiting_dots_);
    archive.sync("first_read", first_read_);
    archive.sync("first_write", first_write_);
    archive.sync("held", held_);
  });
}

} // namespace vitrine::cores::pc98
