// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// Whether these characters are a Bally BASIC listing: most lines are numbered, and one at least starts with a keyword in
// BASIC's own code. One program in six of TOSEC's isn't known by this: its lines are commands without a number, or data.
[[nodiscard]] bool is_bally_prg(std::span<const std::uint8_t> image);

// The program as text, its keywords spelt out.
[[nodiscard]] std::string bally_listing(std::span<const std::uint8_t> image);

// A Bally BASIC program as .prg (README.md): the characters of a 300 baud tape. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_bally_prg(std::span<const std::uint8_t> image, std::string_view name);

} // namespace vitrine::devices
