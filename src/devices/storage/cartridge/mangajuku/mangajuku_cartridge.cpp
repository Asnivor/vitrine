// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/mangajuku/mangajuku_cartridge.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::devices {

MangajukuCartridge mangajuku_cartridge(std::span<const std::uint8_t> start, std::uint64_t size) {
  constexpr std::uint64_t kBank = 0x8000, kMost = 4 * kBank;
  constexpr std::size_t kLook = 48;
  if (start.size() < kLook || size == 0 || size % kBank != 0 || size > kMost) {
    return MangajukuCartridge::None;
  }
  const auto word = [&](std::size_t at) { return static_cast<unsigned>(start[at]) << 8 | start[at + 1]; };

  // The processor's vectors: the start, and the free-running timer's.
  constexpr std::size_t kTimer = 0x20, kAfter = 0x22;
  const auto unused = [](std::uint8_t value) { return value == 0xFF; };
  const auto program = [&](std::size_t at) { return word(at) >= kLook && word(at) < kBank && word(at) % 2 == 0; };
  if (program(0) && program(kTimer) && std::ranges::all_of(start.subspan(4, kTimer - 4), unused) &&
      std::ranges::all_of(start.subspan(kAfter, kLook - kAfter), unused)) {
    return MangajukuCartridge::Game;
  }
  // Where the pictures are: a window's number, a nought, and an address in the window at 8000h.
  constexpr std::size_t kEntries = 5, kEntry = 4;
  for (std::size_t at = 0; at < kEntries * kEntry; at += kEntry) {
    if (start[at] * kBank >= size || start[at + 1] != 0 || word(at + 2) < kBank) {
      return MangajukuCartridge::None;
    }
  }
  return MangajukuCartridge::Design;
}

} // namespace vitrine::devices
