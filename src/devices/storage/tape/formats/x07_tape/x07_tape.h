// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::devices {

// The Canon X-07's cassette files (.cas, .k7): the bytes that BASIC's CSAVE writes. Ten times D3, a name of six
// letters, and the program.
constexpr std::size_t kX07HeaderSize = 16;

[[nodiscard]] bool is_x07_tape(std::span<const std::uint8_t> data);
// The file as the machine's own signal. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_x07_tape(std::span<const std::uint8_t> data);

} // namespace vitrine::devices
