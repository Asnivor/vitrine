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

// A machine-code file of the TRS-80 Model 100 and its relatives (.co): three words, the address it loads at, its length
// and the address it starts at (0: none), then the bytes.
struct M100Program {
  std::uint16_t load = 0;
  std::uint16_t start = 0;
  std::span<const std::uint8_t> bytes;
};
[[nodiscard]] std::optional<M100Program> read_m100_program(std::span<const std::uint8_t> file);

// Whose tape: the Model 100's and the Olivetti M10's, or the NEC PC-8201's, whose bits are longer and have pilot tones.
enum class M100Tape : std::uint8_t { Tandy, Nec };

// The program as CSAVEM (or the PC-8201's BSAVE "CAS:") would have recorded it, for CLOADM and RUNM "CAS:" (or BLOAD).
// Throws TapeFormatError for anything else.
[[nodiscard]] std::vector<TapeBlock> read_m100_co(std::span<const std::uint8_t> file, std::string_view name,
                                                  M100Tape tape = M100Tape::Tandy);

} // namespace vitrine::devices
