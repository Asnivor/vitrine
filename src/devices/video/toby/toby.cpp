// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/devices/bus/nubus/nubus_m2video.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/video/toby/toby.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// The card decodes 20 bits of the address, so everything repeats each megabyte.
constexpr std::uint32_t kAddressMask = 0xfffff;
constexpr std::uint32_t kController = 0x80000; // the TFB's registers
constexpr std::uint32_t kPalette = 0x90000;
constexpr std::uint32_t kInterrupts = 0xa0000;
constexpr std::uint32_t kBlanking = 0xd0000;
constexpr std::uint32_t kRegionMask = 0xf0000;
constexpr std::uint32_t kPictureStart = 0x20;
constexpr std::uint32_t kShortestRow = 128; // bytes, at one bit a pixel; each depth doubles it

} // namespace

TobyCard::TobyCard(std::span<const std::uint8_t> rom)
    : rom_(nubus_declaration_rom(rom, true)), memory_(kMemorySize, 0xff) {}

void TobyCard::reset() {
  interrupt_disabled_ = true;
  interrupt_ = false;
  depth_ = 0;
}

std::uint8_t TobyCard::peek(std::uint32_t address) const {
  address &= kAddressMask;
  if (address < kMemorySize) {
    return static_cast<std::uint8_t>(~memory_[address]);
  }
  const auto rom_start = static_cast<std::uint32_t>(kAddressMask + 1 - rom_.size());
  return address >= rom_start ? rom_[address - rom_start] : 0;
}

std::uint32_t TobyCard::read(std::uint32_t address, int bytes, const NubusBeam& beam) {
  address &= kAddressMask;
  if (address < kMemorySize) {
    return ~nubus_load(memory_, address, bytes) & nubus_lanes(0xffffffff, 0, bytes);
  }
  switch (address & kRegionMask) {
  case kPalette: // on lane 0
    return nubus_lanes(static_cast<std::uint32_t>(palette_read(address)) << 24, address, bytes);
  case kBlanking: // on lane 3
    return nubus_lanes(beam.line >= kRaster.height ? 0u : 0xffu, address, bytes);
  default: {
    std::uint32_t value = 0;
    for (int i = 0; i < bytes; ++i) {
      value = (value << 8) | peek(address + static_cast<std::uint32_t>(i));
    }
    return value;
  }
  }
}

void TobyCard::write(std::uint32_t address, std::uint32_t value, int bytes) {
  address &= kAddressMask;
  if (address < kMemorySize) {
    nubus_store(memory_, address, ~value, bytes);
    return;
  }
  const std::uint32_t lanes = nubus_smear(value, bytes);
  switch (address & kRegionMask) {
  case kController: {
    const std::size_t reg = (address >> 2) & 15;
    regs_[reg] = static_cast<std::uint8_t>(~lanes);
    if (reg == kMisc2) {
      depth_ = (regs_[kMisc2] >> 4) & 3;
    }
    break;
  }
  case kPalette:
    if ((address & 3) == 0) {
      palette_write(address, static_cast<std::uint8_t>(~(lanes >> 24)));
    }
    break;
  case kInterrupts:
    // one address lets the interrupt through and clears it, the next holds it off
    interrupt_disabled_ = (address & 4) != 0;
    interrupt_ = interrupt_ && interrupt_disabled_;
    break;
  default:
    break;
  }
}

// The Bt453: an address register, and the colours at it, three bytes each.
std::uint8_t TobyCard::palette_read(std::uint32_t address) {
  switch ((address >> 2) & 3) {
  case 1:
  case 3:
    return static_cast<std::uint8_t>(~palette_index_);
  case 2: {
    const std::uint8_t value = palette_[std::size_t{palette_index_} * 3 + palette_part_];
    if (++palette_part_ == 3) {
      palette_part_ = 0;
      ++palette_index_;
    }
    return static_cast<std::uint8_t>(~value);
  }
  default:
    return 0;
  }
}

void TobyCard::palette_write(std::uint32_t address, std::uint8_t value) {
  switch ((address >> 2) & 3) {
  case 1:
  case 3:
    palette_index_ = value;
    palette_part_ = 0;
    break;
  case 2:
    palette_[std::size_t{palette_index_} * 3 + palette_part_] = value;
    if (++palette_part_ == 3) {
      palette_part_ = 0;
      ++palette_index_;
    }
    break;
  default:
    break;
  }
}

void TobyCard::draw(int row, std::span<std::uint32_t> pixels) const {
  // A pixel of fewer than eight bits is the high bits of its place in the palette.
  const int bits = bits_per_pixel();
  const int per_byte = 8 / bits;
  const auto mask = static_cast<std::uint8_t>(0xff00 >> bits);
  std::uint32_t source = kPictureStart + static_cast<std::uint32_t>(row) * (kShortestRow << depth_);
  std::array<std::uint32_t, 256> colours;
  for (std::size_t i = 0; i < colours.size(); ++i) {
    colours[i] = 0xff000000u | static_cast<std::uint32_t>(palette_[3 * i] << 16) |
                 static_cast<std::uint32_t>(palette_[3 * i + 1] << 8) | palette_[3 * i + 2];
  }
  const auto width = std::min(pixels.size(), static_cast<std::size_t>(kRaster.width));
  for (std::size_t x = 0; x < width;) {
    const std::uint8_t byte = memory_[source++ & (kMemorySize - 1)];
    for (int i = 0; i < per_byte && x < width; ++i) {
      pixels[x++] = colours[static_cast<std::uint8_t>(byte << (i * bits)) & mask];
    }
  }
}

void TobyCard::sync_state(emu::StateArchive& archive) {
  archive.section("TobyCard", 1, [&] {
    archive.sync_array("Memory", std::span(memory_));
    archive.sync_array("Registers", std::span(regs_));
    archive.sync_array("Palette", std::span(palette_));
    archive.sync("PaletteIndex", palette_index_);
    archive.sync("PalettePart", palette_part_);
    archive.sync("Depth", depth_);
    archive.sync("InterruptDisabled", interrupt_disabled_);
    archive.sync("Interrupt", interrupt_);
  });
  if (archive.is_reading()) {
    palette_part_ %= 3;
    depth_ &= 3;
  }
}

} // namespace vitrine::devices
