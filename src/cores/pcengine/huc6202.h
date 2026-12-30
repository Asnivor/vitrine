// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::pcengine {

// SuperGrafx HuC6202. Each combination of the two window comparators picks
// one nibble of access and priority bits. Both VDCs feed a common VCE.
class HuC6202 {
public:
  std::array<std::uint8_t, 7> registers_{0x11, 0x11};
  bool second() const { return (registers_[6] & 1) != 0; }
  std::uint8_t read(int port) const;
  void write(int port, std::uint8_t value);
  void mix(std::span<std::uint16_t> first, std::span<const std::uint16_t> second, int divider) const;
};
} // namespace vitrine::cores::pcengine
