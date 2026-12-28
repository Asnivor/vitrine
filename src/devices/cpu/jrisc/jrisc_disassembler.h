// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Jaguar's RISC processors, in Atari's notation. See README.md.

#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace vitrine::devices {

struct JaguarRiscLine {
  std::string text;
  int bytes;
};

// `words` are the instruction and the two words after it.
JaguarRiscLine jaguar_risc_disassemble(std::uint32_t address, const std::array<std::uint16_t, 3>& words, bool dsp);

} // namespace vitrine::devices
