// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::devices {

// The KIM-1's tape files (.kim, .kim1): "KIM1", the address and the length (low bytes first), the file's number and the
// bytes.
struct KimTape {
  std::uint16_t address = 0;
  std::uint8_t id = 0;
  std::vector<std::uint8_t> data;
};

[[nodiscard]] bool is_kim_tape(std::span<const std::uint8_t> file);
// Throws TapeFormatError.
[[nodiscard]] KimTape read_kim_file(std::span<const std::uint8_t> file);
// The signal the KIM-1's monitor records for it, a block; the SYM-1 and the AIM-65 read it too.
[[nodiscard]] TapeBlock kim_tape_block(const KimTape& tape);
[[nodiscard]] std::vector<TapeBlock> read_kim_tape(std::span<const std::uint8_t> file);

} // namespace vitrine::devices
