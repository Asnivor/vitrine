// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Olivier Galibert
// Derived from: MAME @ db241df3f0 src/mame/misc/mindset.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/mindset/coprocessor.h"

#include <cstddef>

namespace vitrine::cores::mindset {
namespace {

// The words of an order.
enum Field : std::uint8_t {
  kMode = 0,
  kSource = 2,
  kSourceShift = 4,
  kDestination = 6,
  kDestinationShift = 8,
  kWidth = 10,
  kHeight = 12,
  kSourceStep = 14,
  kDestinationStep = 16,
  kReadMask = 18,
  kSourceSegment = 20,
  kDestinationSegment = 22,
  kWriteMask = 24,
};

// An order's mode.
constexpr int kWholeWords = 0x4000;
constexpr int kFill = 0x0200;
constexpr int kAdvanceSource = 0x0100;
constexpr int kTransparent = 0x0040;

constexpr std::uint32_t linear(std::uint16_t segment, std::uint16_t offset) {
  return (static_cast<std::uint32_t>(segment) << 4) + offset;
}

// The lowest `bits`.
constexpr std::uint16_t low_bits(int bits) { return static_cast<std::uint16_t>((1U << bits) - 1U); }

std::uint16_t combine(int how, std::uint16_t source, std::uint16_t destination) {
  const int first = (how & 4) != 0 ? ~source : source;
  int result = first;
  switch (how & 3) {
  case 1:
    result = first & destination;
    break;
  case 2:
    result = first | destination;
    break;
  case 3:
    result = first ^ destination;
    break;
  default:
    break;
  }
  return static_cast<std::uint16_t>(result);
}

// All the bits of the pixels that aren't 0, for pixels of 1, 2, 4 or 8 bits.
std::uint16_t opaque_pixels(std::uint16_t source, int size) {
  unsigned mask = source;
  switch (size) {
  case 1:
    mask |= mask >> 1;
    mask = (mask & 0x5555U) * 0x3U;
    break;
  case 2:
    mask |= mask >> 2;
    mask |= mask >> 1;
    mask = (mask & 0x1111U) * 0xFU;
    break;
  case 3:
    mask |= mask >> 4;
    mask |= mask >> 2;
    mask |= mask >> 1;
    mask = (mask & 0x0101U) * 0xFFU;
    break;
  default:
    break;
  }
  return static_cast<std::uint16_t>(mask);
}

} // namespace

std::uint16_t Coprocessor::read(std::uint32_t address) {
  constexpr std::uint32_t kRomStart = 0xF8000;
  ++accesses_;
  address &= 0xFFFFE;
  std::span<const std::uint8_t> memory;
  if (address < ram_.size()) {
    memory = ram_;
  } else if (address >= kVideoStart && address - kVideoStart < video_.size()) {
    memory = video_;
    address -= kVideoStart;
  } else if (address >= kRomStart) {
    memory = rom_;
    address -= kRomStart;
  } else {
    return 0xFFFF;
  }
  return static_cast<std::uint16_t>(memory[address] << 8 | memory[address + 1]);
}

void Coprocessor::write(std::uint32_t address, std::uint16_t value) {
  ++accesses_;
  address &= 0xFFFFE;
  std::span<std::uint8_t> memory;
  if (address < ram_.size()) {
    memory = ram_;
  } else if (address >= kVideoStart && address - kVideoStart < video_.size()) {
    memory = video_;
    address -= kVideoStart;
  } else {
    return;
  }
  memory[address] = static_cast<std::uint8_t>(value >> 8);
  memory[address + 1] = static_cast<std::uint8_t>(value);
}

int Coprocessor::start() {
  constexpr std::uint32_t kGlobalMode = 0xBFD76;
  constexpr std::uint32_t kPacketOffset = 0xBFD78;
  constexpr std::uint32_t kPacketSegment = 0xBFD7A;
  accesses_ = 0;
  const std::uint16_t global_mode = read(kGlobalMode);
  if (global_mode != 0x0005 && global_mode != 0x0101) {
    return accesses_;
  }
  const std::uint32_t packet = linear(read(kPacketSegment), read(kPacketOffset));
  const std::uint16_t mode = read(packet + kMode);
  if ((mode & kFill) != 0) {
    fill(read(packet + kSourceSegment), read(packet + kSource), read(packet + kDestinationSegment),
         read(packet + kDestination), read(packet + kWidth) / 2);
  } else if ((mode & kWholeWords) != 0) {
    copy_words(packet);
  } else {
    copy(packet, mode);
  }
  return accesses_;
}

void Coprocessor::fill(std::uint16_t source_segment, std::uint16_t source, std::uint16_t segment, std::uint16_t address,
                       int words) {
  const std::uint16_t value = read(linear(source_segment, source));
  for (int i = 0; i < words; ++i) {
    write(linear(segment, address), value);
    address = static_cast<std::uint16_t>(address + 2);
  }
}

void Coprocessor::copy_words(std::uint32_t packet) {
  const std::uint16_t source_segment = read(packet + kSourceSegment);
  const std::uint16_t segment = read(packet + kDestinationSegment);
  const int words = (read(packet + kWidth) + 15) >> 4;
  const int height = read(packet + kHeight);
  const std::uint16_t source_step = read(packet + kSourceStep);
  const std::uint16_t step = read(packet + kDestinationStep);
  std::uint16_t source_row = read(packet + kSource);
  std::uint16_t row = read(packet + kDestination);
  for (int y = 0; y < height; ++y) {
    for (int word = 0; word < words; ++word) {
      const int offset = word * 2;
      write(linear(segment, static_cast<std::uint16_t>(row + offset)),
            read(linear(source_segment, static_cast<std::uint16_t>(source_row + offset))));
    }
    source_row = static_cast<std::uint16_t>(source_row + source_step);
    row = static_cast<std::uint16_t>(row + step);
  }
}

// A shift is the number of the first pixel's top bit in its word.
void Coprocessor::copy(std::uint32_t packet, std::uint16_t mode) {
  const std::uint16_t source_segment = read(packet + kSourceSegment);
  const std::uint16_t segment = read(packet + kDestinationSegment);
  const int source_shift = read(packet + kSourceShift) & 15;
  const int shift = read(packet + kDestinationShift) & 15;
  const int width = read(packet + kWidth);
  const int height = read(packet + kHeight);
  const std::uint16_t source_step = read(packet + kSourceStep);
  const std::uint16_t step = read(packet + kDestinationStep);
  const std::uint16_t read_mask = read(packet + kReadMask);
  const std::uint16_t write_mask = read(packet + kWriteMask);
  std::uint16_t source_row = read(packet + kSource);
  std::uint16_t row = read(packet + kDestination);

  // The masks of a row's first word, its last one and those between.
  const auto allowed = static_cast<std::uint16_t>((std::uint32_t{write_mask} << 16 | write_mask) >> (15 - shift));
  std::uint16_t first_mask = low_bits(shift + 1);
  auto last_mask = static_cast<std::uint16_t>(~low_bits((shift - width + 1) & 15));
  if (shift >= width) {
    first_mask = static_cast<std::uint16_t>(first_mask & ~low_bits(shift - width + 1));
    last_mask = first_mask;
  }

  const bool preload = shift > source_shift;
  const int source_up = 15 - source_shift;
  const int down = (preload ? 31 : 15) - shift;
  const int words = (width + (15 - shift) + 15) >> 4;
  const bool advances = (mode & kAdvanceSource) != 0;

  for (int y = 0; y < height; ++y) {
    std::uint16_t source = source_row;
    std::uint16_t address = row;
    std::uint32_t bits = 0;
    const auto next_source = [&] {
      const std::uint32_t word = read(linear(source_segment, source));
      if (advances) {
        source = static_cast<std::uint16_t>(source + 2);
      }
      return word << source_up;
    };
    if (preload) {
      bits = next_source();
    }
    for (int word = 0; word < words; ++word) {
      bits = bits << 16 | next_source();
      const auto value = static_cast<std::uint16_t>(bits >> down & read_mask);
      const std::uint16_t old = read(linear(segment, address));
      const std::uint16_t result = combine(mode >> 2 & 7, value, old);
      int mask = word == 0 ? first_mask : word == words - 1 ? last_mask : 0xFFFF;
      mask &= allowed;
      if ((mode & kTransparent) != 0) {
        mask &= opaque_pixels(value, mode >> 11 & 3);
      }
      write(linear(segment, address), static_cast<std::uint16_t>((old & ~mask) | (result & mask)));
      address = static_cast<std::uint16_t>(address + 2);
    }
    if (advances) {
      source_row = static_cast<std::uint16_t>(source_row + source_step);
    }
    row = static_cast<std::uint16_t>(row + step);
  }
}

} // namespace vitrine::cores::mindset
