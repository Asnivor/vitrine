// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// Robotron KC 85 cassette images (MAME's kc_cas.cpp, BSD-3-Clause). The machine stores the tape as
// 128-byte records, each sent as a block id, 128 data bytes and an 8-bit checksum; a 1 bit is one
// 1200 Hz cycle, a 0 bit one 2400 Hz cycle and every byte ends with a 600 Hz separator cycle.
//
// Recognised images:
//   .kcc, .kcb   raw records, no header (the id counts from 1, the last record's id is 0xFF)
//   .tap         a 16-byte header "KC-TAPE by AF" (MAME reads the signature from byte 1), then
//                [id][128 data] records; several files may follow, each with its own header
//   .tp2, .853, .854, .855   a "KC85" 16-byte header then [id][128 data][checksum] records
//   .kcm         as .tp2 with no header
//   .sss         BASIC data missing the first 11 bytes of its header; the header is rebuilt
[[nodiscard]] bool is_kc_cas(std::span<const std::uint8_t> data, std::string_view name);

// The whole image as the deck's blocks, one block per 128-byte record, timed in 3.5 MHz T-states.
// Throws TapeFormatError on an empty or malformed image.
[[nodiscard]] std::vector<TapeBlock> read_kc_cas(std::span<const std::uint8_t> data, std::string_view name);

} // namespace vitrine::devices
