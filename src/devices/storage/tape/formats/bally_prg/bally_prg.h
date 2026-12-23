// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A Bally BASIC program as .prg (README.md): the characters of a 300 baud tape. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_bally_prg(std::span<const std::uint8_t> image, std::string_view name);

} // namespace vitrine::devices
