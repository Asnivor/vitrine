// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/atari_dos/atari_program.h"

#include <algorithm>
#include <cstddef>

namespace vitrine::devices {

namespace {

constexpr std::uint16_t kRunAddress = 0x02E0;
constexpr std::uint16_t kInitAddress = 0x02E2;

} // namespace

bool is_atari_program(std::span<const std::uint8_t> file) {
  return file.size() >= 6 && file[0] == 0xFF && file[1] == 0xFF;
}

AtariProgram read_atari_program(std::span<const std::uint8_t> file) {
  AtariProgram program;
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(file[at] | file[at + 1] << 8); };
  for (std::size_t at = 0; at + 4 <= file.size();) {
    if (word(at) == 0xFFFF) {
      at += 2;
      continue;
    }
    const auto start = word(at), end = word(at + 2);
    at += 4;
    if (end < start) {
      program.cut_short = true; // no segment: what follows can't be told
      break;
    }
    const auto length = static_cast<std::size_t>(end - start) + 1;
    const auto data = file.subspan(at, std::min(length, file.size() - at));
    program.cut_short = data.size() < length;
    program.segments.push_back({start, data});
    at += data.size();
    // the two vectors may be in one segment, or in a longer one that covers them
    const auto vector = [&](std::uint16_t address) -> std::optional<std::uint16_t> {
      if (start > address || address + 1u >= start + data.size()) {
        return std::nullopt;
      }
      const auto offset = static_cast<std::size_t>(address - start);
      return static_cast<std::uint16_t>(data[offset] | data[offset + 1] << 8);
    };
    if (const auto run = vector(kRunAddress)) {
      program.run = run;
    }
    if (const auto init = vector(kInitAddress)) {
      program.inits.push_back(*init);
    }
  }
  return program;
}

} // namespace vitrine::devices
