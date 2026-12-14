// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <span>
#include <vector>

namespace vitrine::cores::galaksija {

// GTP, the Galaksija's tape image: a sequence of blocks, each a type byte, a 16-bit little-endian
// payload length and two bytes, then the payload. Standard (0) and turbo (1) data blocks hold the
// ROM loader's byte stream: 0xA5, a start address, an end address, the bytes, and a checksum; a
// name block (0x10) carries a file name. Each standard block becomes one pure-data tape block
// whose waveform is MAME's gtp_cas.cpp: 100 zero sync bytes, then each byte at 3.4 ms.
[[nodiscard]] bool looks_like_gtp(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<devices::TapeBlock> read_gtp(std::span<const std::uint8_t> image);

} // namespace vitrine::cores::galaksija
