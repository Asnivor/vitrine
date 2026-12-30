// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// What an Apple II's monitor writes at a time: a tone, the bytes and their sum.
struct Apple2TapeRecord {
  std::vector<std::uint8_t> data; // without the sum
  bool good = false;              // the sum is right
  std::int64_t start = 0;         // when its tone ends and its bytes begin, from the start of the tape: 3.5 MHz clock
  std::int64_t end = 0;           // and when its bytes end
};

// The records on a recording of an Apple II cassette, up to `limit` of them. Noise before a record's tone does no harm.
[[nodiscard]] std::vector<Apple2TapeRecord> read_apple2_tape(std::span<const TapeBlock> tape, std::size_t limit);

// A WAV's signal, read the way that loses fewest of its records.
[[nodiscard]] std::vector<TapeBlock> read_apple2_wav(std::span<const std::uint8_t> wav);

enum class Apple2TapeKind : std::uint8_t {
  kNothing,      // no record that can be read
  kIntegerBasic, // two bytes, a program's length, before the program
  kApplesoft,    // three: the length and whether the program runs by itself
  kMemory,       // a part of the memory. The tape doesn't say which.
};
[[nodiscard]] Apple2TapeKind apple2_tape_kind(std::span<const Apple2TapeRecord> records);

} // namespace vitrine::devices
