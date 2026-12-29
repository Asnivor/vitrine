// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0 src/mame/trs/trs80_quik.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/trs80_cmd/trs80_cmd.h"

#include <algorithm>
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
    program.odd_records |= type >= 0x20;
    if (type == kBlock || type == kTransfer) {
      const std::size_t whole = type == kBlock && length < 3 ? length + 256 : std::max<std::size_t>(length, 2);
      if (at + whole > file.size() || (type == kTransfer && length == 1)) {
        return std::nullopt;
      }
      const auto address = static_cast<std::uint16_t>(file[at] | file[at + 1] << 8);
      if (type == kTransfer) {
        program.start = address;
        break;
      }
      program.blocks.push_back({address, file.subspan(at + 2, whole - 2)});
      at += whole;
      continue;
    }
    if (at + length > file.size()) {
      return std::nullopt;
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
