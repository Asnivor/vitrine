// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/olivetti/m20.cpp (BSD-3-Clause, copyright-holders Christian Grossler)

#include "cores/m20/memory_map.h"

namespace vitrine::cores::m20 {
namespace {

constexpr std::size_t kMotherboard = 0x20000;
constexpr std::size_t kSmallCard = 0x8000;
constexpr std::size_t kLargeCard = 0x20000;

} // namespace

MemoryMap::MemoryMap(std::size_t size) {
  constexpr auto kNone = kNothing;
  // The first block of the entry, how many, and where the program and the data accesses go.
  static constexpr Entry kBoard[] = {
      {0x00, 1, 0x04000, 0x04000}, {0x01, 3, 0x08000, kNone},   {0x04, 3, 0x08000, 0x14000},
      {0x08, 3, 0x14000, 0x14000}, {0x0C, 1, 0x00000, 0x00000}, {0x14, 3, kNone, 0x08000},
      {0x18, 3, 0x08000, 0x08000}, {0x20, 2, 0x08000, 0x18000}, {0x24, 2, 0x18000, 0x18000},
      {0x28, 2, 0x08000, 0x08000},
  };
  static constexpr Entry kSmall1[] = {
      {0x01, 1, kNone, 0x24000}, {0x07, 1, kNone, 0x20000},   {0x0B, 1, 0x20000, 0x20000},
      {0x22, 1, 0x24000, kNone}, {0x2A, 1, 0x24000, 0x24000},
  };
  static constexpr Entry kSmall2[] = {
      {0x02, 2, kNone, 0x28000},   {0x22, 1, kNone, 0x2C000},   {0x23, 1, 0x28000, kNone},
      {0x26, 1, 0x2C000, 0x2C000}, {0x2B, 1, 0x28000, 0x28000},
  };
  static constexpr Entry kSmall3[] = {
      {0x11, 2, kNone, 0x30000},   {0x23, 1, kNone, 0x30000}, {0x27, 1, 0x30000, 0x30000},
      {0x2C, 1, 0x34000, 0x34000}, {0x30, 1, kNone, 0x34000},
  };
  static constexpr Entry kLarge1[] = {
      {0x01, 1, kNone, 0x24000},   {0x07, 1, kNone, 0x20000},   {0x0B, 1, 0x20000, 0x20000},
      {0x22, 2, 0x24000, 0x2C000}, {0x26, 2, 0x2C000, 0x2C000}, {0x2A, 2, 0x24000, 0x24000},
      {0x2C, 3, 0x34000, 0x34000},
  };
  static constexpr Entry kLarge2[] = {{0x02, 2, kNone, 0x40000}, {0x2F, 8, 0x40000, 0x40000}};
  static constexpr Entry kLarge3[] = {
      {0x11, 2, kNone, 0x60000}, {0x37, 8, 0x60000, 0x60000}, {0x3F, 1, 0x60000, 0x60000}};

  program_.fill(kNothing);
  data_.fill(kNothing);
  const auto add_all = [this](const auto& entries) {
    for (const Entry& entry : entries) {
      add(entry);
    }
  };
  add_all(kBoard);
  const std::size_t extra = size - kMotherboard;
  if (extra != 0 && extra < kLargeCard) {
    add_all(kSmall1);
    if (extra >= 2 * kSmallCard) {
      add_all(kSmall2);
    }
    if (extra >= 3 * kSmallCard) {
      add_all(kSmall3);
    }
  } else if (extra != 0) {
    add_all(kLarge1);
    if (extra >= 2 * kLargeCard) {
      add_all(kLarge2);
    }
    if (extra >= 3 * kLargeCard) {
      add_all(kLarge3);
    }
  }
}

void MemoryMap::add(const Entry& entry) {
  for (std::size_t i = 0; i < entry.count; ++i) {
    const auto step = static_cast<std::int32_t>(i * kBlockSize);
    if (entry.program != kNothing) {
      program_[entry.first + i] = entry.program + step;
    }
    if (entry.data != kNothing) {
      data_[entry.first + i] = entry.data + step;
    }
  }
}

} // namespace vitrine::cores::m20
