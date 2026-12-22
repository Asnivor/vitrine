// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::lviv {

// A recording as the machine's emulators keep it (.lvt, .lvr; a program's further parts are .lv0, .lv1...):
// "LVOV/2.0/", the recording's type, its name of six characters and its bytes.
struct Recording {
  static constexpr std::uint8_t kMachineCode = 0xD0; // BSAVE: begins with the first, last and start addresses
  static constexpr std::uint8_t kBasic = 0xD3;       // CSAVE

  std::uint8_t type = kMachineCode;
  std::string name;
  std::vector<std::uint8_t> data;
};

// Throws devices::TapeFormatError.
[[nodiscard]] Recording read_lvt(std::span<const std::uint8_t> image);

// The signal BASIC writes for it: a header (a long leader, the type ten times and the name) and the bytes behind a
// short leader. A 1 is two waves in the time of a 0's one; a byte is a 0, its bits from the lowest, and two 1s.
[[nodiscard]] std::vector<devices::TapeBlock> tape_blocks(const Recording& recording);

} // namespace vitrine::cores::lviv
