// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::devices {

// A TI-99/4A command module's .rpk: a zip of its ROMs with a layout.xml that says which socket each goes in.
struct RpkFile {
  std::string board; // "standard", "paged", "paged12k", "minimem"...
  std::vector<std::pair<std::string, std::vector<std::uint8_t>>>
      sockets; // "grom_socket" and its bytes; RAM's aren't here
};

[[nodiscard]] bool is_rpk(std::span<const std::uint8_t> image);
// Throws std::runtime_error.
[[nodiscard]] RpkFile read_rpk(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
