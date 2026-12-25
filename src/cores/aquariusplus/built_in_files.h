// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::aquariusplus {

// One of the files inside the coprocessor, which the machine starts from.
struct BuiltInFile {
  std::string name;
  std::uint16_t date = 0;
  std::uint16_t time = 0;
  std::vector<std::uint8_t> data;
};

// Unpacks the firmware's romfs.bin: a table of records, then each file packed as .xz. Throws std::runtime_error if it
// isn't one.
[[nodiscard]] std::vector<BuiltInFile> read_built_in_files(std::span<const std::uint8_t> image);

} // namespace vitrine::cores::aquariusplus
