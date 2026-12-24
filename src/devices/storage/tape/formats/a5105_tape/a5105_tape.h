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

// The Robotron A 5105 writes its cassettes as the MSX does, bit for bit, so an MSX CAS file is a tape of it too.

// The length of a tokenised RBASIC program in a file of SAVE's (&FF, then the lines from &8001 on), without what
// follows its end on the disk it was copied from. Nothing if the file isn't one.
[[nodiscard]] std::optional<std::size_t> a5105_program_length(std::span<const std::uint8_t> file);

// The recording that CSAVE makes of such a program, named after its file, or a CAS file's own. Throws TapeFormatError
// for anything else.
[[nodiscard]] std::vector<TapeBlock> read_a5105_tape(std::span<const std::uint8_t> file, std::string_view name);

} // namespace vitrine::devices
