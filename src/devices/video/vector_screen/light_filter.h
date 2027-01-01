// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>

namespace vitrine::devices {

// What one dot of a sheet before a tube does to the light: how much of red, green and blue it lets through, 256 being all,
// and what is seen of itself in the light of the room.
struct LightFilter {
  std::array<std::uint16_t, 3> through{256, 256, 256};
  std::array<std::uint8_t, 3> own{};

  bool operator==(const LightFilter&) const = default;
};

} // namespace vitrine::devices
