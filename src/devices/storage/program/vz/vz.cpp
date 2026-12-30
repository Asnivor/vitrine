// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/vtech/vtech1.cpp (the .vz loader)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#include "devices/storage/program/vz/vz.h"

#include <cstddef>
#include <format>
#include <stdexcept>

namespace vitrine::devices {

namespace {

constexpr std::size_t kHeader = 24;
constexpr std::uint8_t kBasic = 0xF0;
constexpr std::uint8_t kCode = 0xF1;

} // namespace

bool is_vz(std::span<const std::uint8_t> image) {
  return image.size() > kHeader && (image[21] == kBasic || image[21] == kCode) &&
         (image[22] | image[23] << 8) + (image.size() - kHeader) <= 0x10000;
}

VzProgram read_vz(std::span<const std::uint8_t> image, const std::string& name) {
  if (image.size() < kHeader) {
    throw std::runtime_error(name + " is not a .vz snapshot (shorter than its 24-byte header)");
  }
  const auto type = image[21];
  if (type != kBasic && type != kCode) {
    throw std::runtime_error(std::format("{} is not a .vz snapshot (unknown type {:02X})", name, type));
  }
  VzProgram p;
  for (std::size_t i = 4; i < 21 && image[i] != 0; ++i) {
    p.name += static_cast<char>(image[i]);
  }
  p.basic = type == kBasic;
  p.start = static_cast<std::uint16_t>(image[22] | image[23] << 8);
  p.data = image.subspan(kHeader);
  if (p.start + p.data.size() > 0x10000) {
    throw std::runtime_error(name + " runs past the end of memory");
  }
  return p;
}

} // namespace vitrine::devices
