// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0
//               src/mame/nec/pc88va.cpp and pc88va_v.cpp (the graphics memory and its raster operations)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc88va/graphics_memory.h"

#include <algorithm>

namespace vitrine::cores::pc88va {
namespace {

constexpr std::uint32_t kPlaneBytes = 0x10000;
constexpr std::uint32_t kHalfBytes = 0x8000;

// Port 518.
constexpr int kRenewOnRead = 0x01;
constexpr int kRenewOnWrite = 0x02;
constexpr int kAlternate = 0x04; // the two patterns take turns
constexpr int kCompare = 0x20;

// Each bit of the operation is the answer for one combination of the pattern (4), what is written (2) and what is there (1).
std::uint8_t combine(std::uint8_t operation, std::uint8_t there, std::uint8_t written, std::uint8_t pattern) {
  int result = 0;
  for (int term = 0; term < 8; ++term) {
    if ((operation & (1 << term)) != 0) {
      const int first = (term & 1) != 0 ? there : ~there;
      const int second = (term & 2) != 0 ? written : ~written;
      const int third = (term & 4) != 0 ? pattern : ~pattern;
      result |= first & second & third;
    }
  }
  return static_cast<std::uint8_t>(result);
}

constexpr bool bit(int value, int number) { return (value >> number & 1) != 0; }

} // namespace

void GraphicsMemory::reset() {
  single_ = false;
  together_ = false;
  half_ = 0;
  read_masked_ = 0;
  write_masked_ = 0;
  mode_ = 0;
  compared_.fill(0);
  patterns_ = {};
  pattern_read_ = 0;
  pattern_written_ = 0;
  operations_.fill(0);
  single_mode_ = 0;
  single_patterns_.fill(0);
  single_operations_.fill(0);
}

std::uint8_t GraphicsMemory::read(std::uint32_t offset) {
  offset &= kBytes - 1;
  return single_ || !together_ ? bytes_[offset] : read_planes(offset);
}

void GraphicsMemory::write(std::uint32_t offset, std::uint8_t value) {
  offset &= kBytes - 1;
  if (single_) {
    write_single(offset, value);
  } else if (together_) {
    write_planes(offset, value);
  } else {
    bytes_[offset] = value;
  }
}

std::uint8_t GraphicsMemory::read_planes(std::uint32_t offset) {
  const std::uint32_t address = (offset & (kHalfBytes - 1)) + (half_ != 0 ? kHalfBytes : 0);
  int result = 0xFF;
  for (int plane = 0; plane < kPlanes; ++plane) {
    if (bit(read_masked_, plane)) {
      continue;
    }
    const auto index = static_cast<std::size_t>(plane);
    const std::uint8_t there = bytes_[address + index * kPlaneBytes];
    result &= (mode_ & kCompare) != 0 ? ~(there ^ compared_[index]) : there;
    if ((mode_ & kRenewOnRead) != 0) {
      patterns_[index][bit(pattern_written_, plane) ? 1 : 0] = there;
    }
  }
  if ((mode_ & kRenewOnRead) != 0 && (mode_ & kAlternate) != 0) {
    pattern_written_ ^= 0x0F;
  }
  return static_cast<std::uint8_t>(result);
}

void GraphicsMemory::write_planes(std::uint32_t offset, std::uint8_t value) {
  const std::uint32_t address = (offset & (kHalfBytes - 1)) + (half_ != 0 ? kHalfBytes : 0);
  const auto how = static_cast<WriteMode>(mode_ >> 3 & 3);
  for (int plane = 0; plane < kPlanes; ++plane) {
    if (bit(write_masked_, plane)) {
      continue;
    }
    const auto index = static_cast<std::size_t>(plane);
    std::uint8_t& target = bytes_[address + index * kPlaneBytes];
    const std::uint8_t pattern = patterns_[index][bit(pattern_read_, plane) ? 1 : 0];
    switch (how) {
    case WriteMode::Operation: {
      const std::uint8_t there = target;
      target = combine(operations_[index], there, value, pattern);
      if ((mode_ & kRenewOnWrite) != 0) {
        patterns_[index][bit(pattern_written_, plane) ? 1 : 0] = there;
      }
      break;
    }
    case WriteMode::Pattern:
      target = pattern;
      break;
    case WriteMode::Plain:
      target = value;
      break;
    case WriteMode::None:
      break;
    }
  }
  if ((mode_ & kAlternate) != 0) {
    pattern_read_ ^= 0x0F;
    if ((mode_ & kRenewOnWrite) != 0) {
      pattern_written_ ^= 0x0F;
    }
  }
}

void GraphicsMemory::write_single(std::uint32_t offset, std::uint8_t value) {
  const std::size_t which = (offset >> 16 & 2) | (offset & 1);
  std::uint8_t& target = bytes_[offset];
  switch (static_cast<WriteMode>(single_mode_ >> 3 & 3)) {
  case WriteMode::Operation:
    target = combine(single_operations_[which], target, value, single_patterns_[which]);
    break;
  case WriteMode::Pattern:
    target = single_patterns_[which];
    break;
  case WriteMode::Plain:
    target = value;
    break;
  case WriteMode::None:
    break;
  }
}

std::uint8_t GraphicsMemory::read_port(int port) const {
  const auto plane = static_cast<std::size_t>(port >> 1 & 3);
  switch (port) {
  case 0x510:
    return together_ ? 1 : 0;
  case 0x512:
    return static_cast<std::uint8_t>(half_);
  case 0x514:
    return read_masked_ | 0xF0;
  case 0x516:
    return write_masked_ | 0xF0;
  case 0x518:
    return mode_ & 0x3F;
  case 0x520:
  case 0x522:
  case 0x524:
  case 0x526:
    return compared_[plane];
  case 0x530:
  case 0x532:
  case 0x534:
  case 0x536:
    return patterns_[plane][0];
  case 0x540:
  case 0x542:
  case 0x544:
  case 0x546:
    return patterns_[plane][1];
  case 0x550:
    return pattern_read_ | 0xF0;
  case 0x552:
    return pattern_written_ | 0xF0;
  case 0x560:
  case 0x562:
  case 0x564:
  case 0x566:
    return operations_[plane];
  case 0x580:
    return single_mode_ & 0x18;
  case 0x590:
  case 0x591:
  case 0x592:
  case 0x593:
    return single_patterns_[static_cast<std::size_t>(port & 3)];
  case 0x5A0:
  case 0x5A1:
  case 0x5A2:
  case 0x5A3:
    return single_operations_[static_cast<std::size_t>(port & 3)];
  default:
    return 0xFF;
  }
}

void GraphicsMemory::write_port(int port, std::uint8_t value) {
  const auto plane = static_cast<std::size_t>(port >> 1 & 3);
  switch (port) {
  case 0x510:
    together_ = (value & 1) != 0;
    break;
  case 0x512:
    half_ = value & 1;
    break;
  case 0x514:
    read_masked_ = value & 0x0F;
    break;
  case 0x516:
    write_masked_ = value & 0x0F;
    break;
  case 0x518:
    if ((mode_ & kAlternate) != 0 && (value & kAlternate) == 0) {
      pattern_read_ = 0;
      pattern_written_ = 0;
    }
    mode_ = value;
    break;
  case 0x520:
  case 0x522:
  case 0x524:
  case 0x526:
    compared_[plane] = value;
    break;
  case 0x530:
  case 0x532:
  case 0x534:
  case 0x536:
    patterns_[plane][0] = value;
    break;
  case 0x540:
  case 0x542:
  case 0x544:
  case 0x546:
    patterns_[plane][1] = value;
    break;
  case 0x550:
    pattern_read_ = value & 0x0F;
    break;
  case 0x552:
    pattern_written_ = value & 0x0F;
    break;
  case 0x560:
  case 0x562:
  case 0x564:
  case 0x566:
    operations_[plane] = value;
    break;
  case 0x580:
    single_mode_ = value;
    break;
  case 0x590:
  case 0x591:
  case 0x592:
  case 0x593:
  case 0x5A0:
  case 0x5A1:
  case 0x5A2:
  case 0x5A3:
    // A byte goes to both.
    write_port_word(port & ~1, static_cast<std::uint16_t>(value * 0x101));
    break;
  default:
    break;
  }
}

void GraphicsMemory::write_port_word(int port, std::uint16_t value) {
  auto& target = port >= 0x5A0 ? single_operations_ : single_patterns_;
  const auto first = static_cast<std::size_t>(port & 2);
  target[first] = static_cast<std::uint8_t>(value);
  target[first + 1] = static_cast<std::uint8_t>(value >> 8);
}

void GraphicsMemory::sync_state(emu::StateArchive& archive) {
  archive.section("graphics_memory", 1, [&] {
    archive.sync_array("bytes", std::span(bytes_));
    archive.sync("single", single_);
    archive.sync("together", together_);
    archive.sync("half", half_);
    archive.sync("read_masked", read_masked_);
    archive.sync("write_masked", write_masked_);
    archive.sync("mode", mode_);
    archive.sync_array("compared", std::span(compared_));
    for (auto& pattern : patterns_) {
      archive.sync_array("pattern", std::span(pattern));
    }
    archive.sync("pattern_read", pattern_read_);
    archive.sync("pattern_written", pattern_written_);
    archive.sync_array("operations", std::span(operations_));
    archive.sync("single_mode", single_mode_);
    archive.sync_array("single_patterns", std::span(single_patterns_));
    archive.sync_array("single_operations", std::span(single_operations_));
  });
}

} // namespace vitrine::cores::pc88va
