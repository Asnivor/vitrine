// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vitrine::devices {

struct Sm8500Disassembly {
  std::string text;
  int length = 1;
};

constexpr std::size_t kSm8500Longest = 4; // bytes of an instruction

// `code` is what stands from the address on. The target comes first, as Sharp writes it; r0 to r7 and rr0 to rr14 are
// registers, and a plain number is a place in the register file.
[[nodiscard]] Sm8500Disassembly sm8500_disassemble(std::uint16_t address,
                                                   const std::array<std::uint8_t, kSm8500Longest>& code);

} // namespace vitrine::devices
