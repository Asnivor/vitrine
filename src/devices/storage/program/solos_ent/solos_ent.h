// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// ENT, the text a Sol-20's owner sent to SOLOS's ENTER command: "ENTER 0100", then bytes in hexadecimal, in lines that may
// begin with their address and a colon, and a slash at the end.
struct EntPart {
  std::uint16_t address = 0;
  std::vector<std::uint8_t> bytes;
};

// The parts of memory it fills, in its order. Nothing if it isn't one.
[[nodiscard]] std::optional<std::vector<EntPart>> read_solos_ent(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
