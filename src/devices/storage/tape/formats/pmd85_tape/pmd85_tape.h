// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// One recording of a PMD 85 tape: a header, or what follows one.
struct Pmd85TapeBlock {
  std::vector<std::uint8_t> data;
  bool header = false;
};

// Whether the image holds a PMD 85 program, by the header it starts with.
[[nodiscard]] bool is_pmd85_tape(std::span<const std::uint8_t> image);

// The recordings of a .ptp, or of a .pmd or .02b, told apart by their contents. A header has all its 63 bytes.
// Throws TapeFormatError if there is no program in it.
[[nodiscard]] std::vector<Pmd85TapeBlock> read_pmd85_tape(std::span<const std::uint8_t> image);

enum class Pmd85TapeKind : std::uint8_t {
  kPmd85, // the PMD 85s and Didaktik Alfas
  kMato,
};

// The same as a signal, a block of the tape for each program.
[[nodiscard]] std::vector<TapeBlock> pmd85_tape(std::span<const std::uint8_t> image, Pmd85TapeKind kind);

} // namespace vitrine::devices
