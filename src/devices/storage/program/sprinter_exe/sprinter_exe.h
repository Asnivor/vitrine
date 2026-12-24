// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A program for the Sprinter's Estex DSS (README.md).
[[nodiscard]] bool is_sprinter_exe(std::span<const std::uint8_t> data);

// The program's name on a disk: what `name` has that DOS allows, up to eight letters in capitals, and .EXE.
[[nodiscard]] std::string sprinter_exe_name(std::string_view name);

// A 720K disk, as a PC formats it, with the program on it and nothing else. Throws std::runtime_error for one that
// doesn't fit.
[[nodiscard]] std::vector<std::uint8_t> disk_with_sprinter_exe(std::span<const std::uint8_t> program,
                                                               std::string_view name);

} // namespace vitrine::devices
