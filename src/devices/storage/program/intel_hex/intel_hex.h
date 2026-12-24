// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// Intel's hexadecimal format, in which programs for the 8080 were punched on paper tape: lines of a colon, a length, an
// address, a type, the bytes and a check.
struct IntelHex {
  struct Part {
    std::uint16_t address = 0;
    std::vector<std::uint8_t> bytes;
  };
  std::vector<Part> parts; // in the file's order; lines that follow on are one part
  std::uint16_t start = 0; // from the last line; many files have 0 there whatever their address
  [[nodiscard]] std::uint16_t lowest() const;
};

// Nothing if a line isn't as it should be, its check is wrong or there is no data. Lines without a colon are remarks.
[[nodiscard]] std::optional<IntelHex> read_intel_hex(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
