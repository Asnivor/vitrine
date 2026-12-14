// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>

namespace vitrine::cores::mc10 {

// The machines built from the MC6803 family: Tandy's MC-10 (NTSC, QWERTY), Matra & Hachette's Alice (the French
// MC-10: its ROM, AZERTY keyboard and 50 Hz PAL/SECAM video timing), and the later Alice 32 and Alice 90 (the
// 16K-ROM machines with the EF9345 video controller and the larger RAM).
enum class Model : int { Mc10, Alice, Alice32, Alice90 };

// The Alice 32 and Alice 90 use the EF9345 rather than the MC6847.
[[nodiscard]] constexpr bool uses_ef9345(Model model) { return model == Model::Alice32 || model == Model::Alice90; }

// The BASIC ROM sits at the top of the 64K map: the MC-10/Alice's 8K at &E000, the Alice 32/90's 16K at &C000.
[[nodiscard]] constexpr std::uint16_t rom_base(Model model) { return uses_ef9345(model) ? 0xC000 : 0xE000; }
[[nodiscard]] constexpr std::size_t rom_size(Model model) { return uses_ef9345(model) ? 0x4000 : 0x2000; }

// The RAM starts at &4000 on the MC-10/Alice and at &3000 on the Alice 32/90 (MAME's alice32_state maps).
[[nodiscard]] constexpr std::uint16_t ram_base(Model model) { return uses_ef9345(model) ? 0x3000 : 0x4000; }

} // namespace vitrine::cores::mc10
