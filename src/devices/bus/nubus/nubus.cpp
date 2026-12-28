// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/devices/bus/nubus/nubus.cpp (the declaration ROM's byte lanes), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/bus/nubus/nubus.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::devices {

std::vector<std::uint8_t> nubus_declaration_rom(std::span<const std::uint8_t> chip, bool reversed, std::uint8_t idle) {
  constexpr std::size_t kLanes = 4;
  if (chip.size() < 2) {
    return {};
  }
  std::vector<std::uint8_t> rom(chip.begin(), chip.end());
  if (reversed) {
    std::ranges::reverse(rom);
  }
  // A ROM behind inverting buffers: the byte before the last is always 0 in the format.
  if (rom[rom.size() - 2] == 0xff) {
    for (std::uint8_t& byte : rom) {
      byte = static_cast<std::uint8_t>(~byte);
    }
  }
  // The last byte's low nibble has a bit for each lane used, and its high nibble is that inverted.
  const std::uint8_t lanes = rom.back();
  if (((lanes >> 4) ^ (lanes & 0x0f)) != 0x0f || (lanes & 0x0f) == 0) {
    return {};
  }
  std::size_t used = 0;
  for (std::size_t lane = 0; lane < kLanes; ++lane) {
    used += (lanes >> lane) & 1;
  }
  std::vector<std::uint8_t> shown(rom.size() / used * kLanes, idle);
  std::size_t next = 0;
  for (std::size_t i = 0; i < shown.size(); ++i) {
    if (((lanes >> (i % kLanes)) & 1) != 0) {
      shown[i] = rom[next++];
    }
  }
  return shown;
}

std::uint32_t nubus_load(std::span<const std::uint8_t> memory, std::uint32_t address, int bytes) {
  std::uint32_t value = 0;
  for (int i = 0; i < bytes; ++i) {
    const std::size_t at = static_cast<std::size_t>(address) + static_cast<std::size_t>(i);
    value = (value << 8) | (at < memory.size() ? memory[at] : 0u);
  }
  return value;
}

void nubus_store(std::span<std::uint8_t> memory, std::uint32_t address, std::uint32_t value, int bytes) {
  for (int i = 0; i < bytes; ++i) {
    const std::size_t at = static_cast<std::size_t>(address) + static_cast<std::size_t>(i);
    if (at < memory.size()) {
      memory[at] = static_cast<std::uint8_t>(value >> (8 * (bytes - 1 - i)));
    }
  }
}

} // namespace vitrine::devices
