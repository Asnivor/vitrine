// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/component/processor/tlcs900h/disassembler.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vitrine::devices {

struct Tlcs900Disassembly {
  std::string text;
  int length = 1;
};

constexpr std::size_t kTlcs900Longest = 8; // bytes of an instruction

// `code` is what stands from the address on. The target comes first, as Toshiba writes it.
[[nodiscard]] Tlcs900Disassembly tlcs900_disassemble(std::uint32_t address,
                                                     const std::array<std::uint8_t, kTlcs900Longest>& code);

} // namespace vitrine::devices
