// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"
#include "emu/services.h"

#include <cstdint>
#include <optional>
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

// The recordings of an image one after another: a file has one, joined parts (join_parts) several. Throws
// devices::TapeFormatError.
[[nodiscard]] std::vector<Recording> read_lvt(std::span<const std::uint8_t> image);

// A program's parts as one tape: .lvt or .lvr, then .lv0, .lv1... of the same name. A .lvr wants commands that BASIC
// gets from an extension, which comes first if it is among the files: rashir.lvt, or rashir2.lvt, which reads the
// keyboard with FRE(8) as well. nullopt: the files aren't such parts.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> join_parts(std::span<const emu::NamedFile> files);

// The signal BASIC writes for it: a header (a long leader, the type ten times and the name) and the bytes behind a
// short leader. A 1 is two waves in the time of a 0's one; a byte is a 0, its bits from the lowest, and two 1s.
[[nodiscard]] std::vector<devices::TapeBlock> tape_blocks(const Recording& recording);

} // namespace vitrine::cores::lviv
