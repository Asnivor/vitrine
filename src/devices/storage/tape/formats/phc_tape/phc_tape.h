// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::devices {

// The Sanyo PHC-25's cassette files (.phc): the bytes BASIC's CSAVE writes. Ten bytes of the kind of file, a name of
// six letters, and the contents.
constexpr std::size_t kPhcHeaderSize = 16;
constexpr std::uint8_t kPhcBasic = 0xA5;  // CSAVE
constexpr std::uint8_t kPhcScreen = 0xEA; // CSAVE*: a screen or an array
constexpr std::uint8_t kPhcOther = 0xD3;

[[nodiscard]] bool is_phc_tape(std::span<const std::uint8_t> data);
// The file as the machine's own signal. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_phc_tape(std::span<const std::uint8_t> data);

} // namespace vitrine::devices
