// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vitrine::devices {

struct Lc86kDisassembly {
  std::string text;
  int length = 1;
};

constexpr std::size_t kLc86kLongest = 3; // bytes of an instruction

// `code` is what stands from the address on. The words are those of tools/testrom/cpu_lc86k.py.
[[nodiscard]] Lc86kDisassembly lc86k_disassemble(std::uint16_t address,
                                                 const std::array<std::uint8_t, kLc86kLongest>& code);

} // namespace vitrine::devices
