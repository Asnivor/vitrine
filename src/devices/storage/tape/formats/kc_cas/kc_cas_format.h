// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <optional>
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
//
// The Z 9001 and KC 87 keep the same records with their own numbering and speed (KcCasFlavour::z9001()): a program for
// the operating system counts from 0 and only BASIC's files from 1. Also theirs:
//   .com         memory after a 128-byte header "CD 20 B:.. E:.. S:.." (begin, end and start as words), an emulator
//                plug-in's files; the header record is made from it
[[nodiscard]] bool is_kc_cas(std::span<const std::uint8_t> data, std::string_view name);

// How a machine of the family writes its tape: half waves in 3.5 MHz T-states, leaders in cycles of a 1 bit.
struct KcCasFlavour {
  int bit1_half = 1706;
  int bit0_half = 913;
  int separator_half = 3214;
  int first_leader = 8200;
  int leader = 200;
  bool programs_from_zero = false;

  static constexpr KcCasFlavour kc85() { return {}; }
  // The Z 9001 times half waves with its CTC at 2.4576 MHz / 16: 64, 32 and 128 counts (its OS, &FED6 on).
  static constexpr KcCasFlavour z9001() { return {1458, 729, 2917, 6000, 160, true}; }
};

// The whole image as the deck's blocks, one block per 128-byte record, timed in 3.5 MHz T-states.
// Throws TapeFormatError on an empty or malformed image.
[[nodiscard]] std::vector<TapeBlock> read_kc_cas(std::span<const std::uint8_t> data, std::string_view name,
                                                 const KcCasFlavour& flavour = KcCasFlavour::kc85());

// The 128-byte records of an image, without their numbers: a file's header record and what follows it.
[[nodiscard]] std::vector<std::uint8_t> kc_cas_contents(std::span<const std::uint8_t> data, std::string_view name);

// A recording written back as the KC 85's raw .kcc record layout: 128 data bytes per block. Returns no file
// unless every block decodes to a complete record with its stored checksum.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> write_kcc(std::span<const TapeBlock> blocks);
[[nodiscard]] std::optional<std::vector<std::uint8_t>> write_kc_cas(std::span<const TapeBlock> blocks);

} // namespace vitrine::devices
