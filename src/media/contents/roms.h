// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/contents/contents.h"

#include <cstdint>
#include <span>

namespace vitrine::media {

// ROMs with no heading of a file's, but with what their machine looks for in them.
[[nodiscard]] bool is_msx_rom(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_coleco_rom(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_cbm_rom(std::span<const std::uint8_t> data); // a C64's or VIC-20's that starts by itself
[[nodiscard]] bool is_acorn_rom(std::span<const std::uint8_t> data);
[[nodiscard]] bool is_ql_rom(std::span<const std::uint8_t> data);

// Any of them, or a file that only has a size: its sums, what it says of itself and the machines that take it.
[[nodiscard]] Contents open_rom(const Format& format, std::span<const std::uint8_t> data, std::string_view name);

} // namespace vitrine::media
