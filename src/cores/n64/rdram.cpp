// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/n64/machine.h"

#include <bit>

namespace vitrine::cores::n64 {
namespace {
enum Register { DeviceType, DeviceId, Delay, Mode, Refresh, Row, Ras, MinInterval, AddressSelect, Manufacturer };

std::uint32_t page_number(std::uint32_t id) {
  // A 2 MiB part ignores the low bit of the ID (N64brew RDRAM, IdField).
  return (id >> 27) | ((id & 0x00800000) >> 18) | ((id & 0xff00) >> 2) | ((id & 0x80) << 7);
}

bool enabled(std::uint32_t mode) {
  return (mode & 0x02000000) != 0;
}

bool calibrated(std::uint32_t mode) {
  // CC is active low and interleaved across three bytes. Model one fixed
  // threshold for the power-on current sweep, independent of temperature.
  const auto current = ~mode;
  const auto high = ((current >> 4) & 8) | ((current >> 11) & 16) | ((current >> 18) & 32);
  return high >= 16;
}
} // namespace

void Machine::map_ram() {
  pages_.fill(nullptr);
  for (std::size_t i = 0; i < ram_.size() / kChipSize; ++i) {
    const auto& chip = chips_[i];
    const auto page = configuring_ ? page_number(chip[DeviceId]) : i;
    if (page < pages_.size() && (!configuring_ || (enabled(chip[Mode]) && calibrated(chip[Mode])))) {
      pages_[page] = ram_.data() + i * kChipSize;
    }
  }
}

std::uint32_t Machine::ram_register(std::uint32_t address) const {
  if ((address & 0x80000) != 0) {
    return 0; // Broadcast is write only.
  }
  const auto index = (address >> 2) & 15;
  for (std::size_t i = 0; i < ram_.size() / kChipSize; ++i) {
    const auto& chip = chips_[i];
    if (enabled(chip[Mode]) && page_number(chip[DeviceId]) == ((address >> 11) & 255)) {
      switch (index) {
      case DeviceType:
        return 0xb4190010; // 18 Mbit including the ninth bit
      case Manufacturer:
        return 0x500;
      case Mode:
        return chip[index] ^ 0xc0c0c0c0;
      case Delay:
        return chip[index] | 0x03030203;
      default:
        return chip[index];
      }
    }
  }
  return 0;
}

void Machine::configure_ram(std::uint32_t address, std::uint32_t value) {
  const auto index = (address >> 2) & 15;
  const bool broadcast = (address & 0x80000) != 0;
  bool first_disabled = true;
  for (std::size_t i = 0; i < ram_.size() / kChipSize; ++i) {
    auto& chip = chips_[i];
    // Sin/Sout chain. Enabling one device exposes the next for assignment.
    if (!broadcast) {
      if (!enabled(chip[Mode])) {
        if (!first_disabled) {
          continue;
        }
        first_disabled = false;
      }
      if (page_number(chip[DeviceId]) != ((address >> 11) & 255)) {
        continue;
      }
    }
    if (index == Delay && !configuring_) {
      // IPL3 repeats the first delay write with a halfword offset before
      // the interface and the chips agree on the write latency.
      chip[index] = std::rotl(value, 16) & 0x38381838;
    } else if (index != DeviceType && index < Manufacturer) {
      chip[index] = value;
    }
    if (!broadcast) {
      break;
    }
  }
  configuring_ = true;
  map_ram();
}

} // namespace vitrine::cores::n64
