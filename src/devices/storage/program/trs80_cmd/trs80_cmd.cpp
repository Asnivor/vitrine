// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME src/mame/trs/trs80_quik.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/trs80_cmd/trs80_cmd.h"

#include <cstddef>

namespace vitrine::devices {

std::optional<Trs80Cmd> read_trs80_cmd(std::span<const std::uint8_t> file) {
  enum : std::uint8_t { kBlock = 1, kTransfer = 2, kName = 5 };
  Trs80Cmd program;
  std::size_t at = 0;
  while (at + 2 <= file.size()) {
    const auto type = file[at];
    const std::size_t length = file[at + 1];
    at += 2;
    if (at + length > file.size() || ((type == kBlock || type == kTransfer) && length < 2)) {
      return std::nullopt;
    }
    if (type == kBlock || type == kTransfer) {
      const auto address = static_cast<std::uint16_t>(file[at] | file[at + 1] << 8);
      if (type == kTransfer) {
        program.start = address;
        break;
      }
      at += 2;
      const std::size_t size = length == 2 ? 256 : length - 2;
      if (at + size > file.size()) {
        return std::nullopt;
      }
      program.blocks.push_back({address, file.subspan(at, size)});
      at += size;
      continue;
    }
    if (type == kName) {
      program.name = file.subspan(at, length);
    }
    at += length;
  }
  if (program.blocks.empty() || (!program.start && at != file.size())) {
    return std::nullopt;
  }
  return program;
}

} // namespace vitrine::devices
