// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Nicola Salmoria
// Derived from: MAME @ db241df3f0 src/mame/shared/kabuki.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <span>

namespace vitrine::cores::cpschanger {

// The Kabuki, Capcom's Z80 whose first 32K are scrambled by the address and by a key that a battery keeps: once for
// what it runs and in another way for what it reads.
struct KabukiKey {
  std::uint32_t swaps1;
  std::uint32_t swaps2;
  std::uint16_t address;
  std::uint8_t flips;
};

inline constexpr KabukiKey kWarriorsOfFateKey{0x01234567, 0x54163072, 0x5151, 0x51};
inline constexpr KabukiKey kSlamMastersKey{0x54321076, 0x65432107, 0x3131, 0x19};

// `opcodes` and `data` are as long as `rom`, which starts at address 0.
void decode_kabuki(std::span<const std::uint8_t> rom, const KabukiKey& key, std::span<std::uint8_t> opcodes,
                   std::span<std::uint8_t> data);

} // namespace vitrine::cores::cpschanger
