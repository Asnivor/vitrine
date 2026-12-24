// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// The IQ 151 keeps everything on tape as text: BASIC programs as they are listed (MSAVE and MLOAD), machine code as
// Intel hex (the monitor's W and L). A text file is therefore a recording.

// Whether every byte is one that such a text has: characters of seven bits.
[[nodiscard]] bool is_iq151_text(std::span<const std::uint8_t> file);

// The signal the machine writes for a text, line by line. Throws TapeFormatError for a file that isn't text.
[[nodiscard]] std::vector<TapeBlock> read_iq151_text(std::span<const std::uint8_t> file, std::string_view name);

// What Intel hex puts into memory: from the lowest address to the highest, with zeroes between.
struct Iq151Code {
  std::uint16_t start = 0;
  std::uint16_t entry = 0;     // where the last record says the program starts
  std::size_t longest_record = 0; // in bytes; the monitor writes 80 to a line
  std::vector<std::uint8_t> bytes;
};
// Nothing for a text with a line that isn't such a record, or whose sum is wrong, before the last record.
[[nodiscard]] std::optional<Iq151Code> read_iq151_code(std::span<const std::uint8_t> file);

} // namespace vitrine::devices
