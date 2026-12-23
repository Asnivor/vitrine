// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::iq151 {

// The IQ 151 keeps everything on tape as text: BASIC programs as they are listed (MSAVE and MLOAD), machine code as
// Intel hex (the monitor's W and L). A text file is therefore a recording. This is the signal the machine writes for
// one, line by line. Throws devices::TapeFormatError for a file that isn't text.
[[nodiscard]] std::vector<devices::TapeBlock> read_text_tape(std::span<const std::uint8_t> file, std::string_view name);

// Whether every byte is one that such a text has: characters of seven bits.
[[nodiscard]] bool is_text(std::span<const std::uint8_t> file);

} // namespace vitrine::cores::iq151
