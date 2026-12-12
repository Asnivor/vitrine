// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::zx80 {

// A .O (ZX80) or .P (ZX81) file: the bytes a SAVE wrote, the loader taking them from &4000 upward. Turned into
// the ROM's pulse-width tape: a quiet lead-in, then each byte most significant bit first, a short high pulse
// for a 0 and a long one for a 1, each followed by the gap that ends the bit.
[[nodiscard]] std::vector<devices::TapeBlock> rom_tape(std::span<const std::uint8_t> data, bool zx81,
                                                       const std::string& title);

// A .O or .P file's name, by extension (lower case, without the dot).
[[nodiscard]] bool is_rom_tape_name(std::string_view name);

} // namespace vitrine::cores::zx80
