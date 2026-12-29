// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vitrine::devices {

struct H8300Disassembly {
  std::string text;
  int length = 2;
};

constexpr std::size_t kH8300Longest = 4; // bytes of an instruction

// `code` is what stands from the address on. The source comes first, as Hitachi writes it.
[[nodiscard]] H8300Disassembly h8300_disassemble(std::uint16_t address,
                                                 const std::array<std::uint8_t, kH8300Longest>& code);

} // namespace vitrine::devices
