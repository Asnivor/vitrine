// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::devices {

// A line of a Nascom's .nas, which is memory as text: an address and up to eight bytes, in hexadecimal.
struct NasLine {
  std::uint16_t address = 0;
  std::vector<std::uint8_t> bytes;
};

// Its lines, in their order; what else is in it (the "." at the end, a check after the bytes) is passed over. A line
// ends with a line feed, or with 1F, which is Nas-Sys's own. Nothing if there is no such line, or one has something
// else where its bytes should be.
[[nodiscard]] std::optional<std::vector<NasLine>> read_nas(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
