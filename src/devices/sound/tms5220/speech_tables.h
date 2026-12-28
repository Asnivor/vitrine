// SPDX-License-Identifier: BSD-3-Clause
// Copyright-holders: Frank Palazzolo, Couriersud, Jonathan Gevaryahu
// Derived from: MAME @ db241df3f0 src/devices/sound/tms5110r.hxx @ 2d5bb2dc20176f765a5fb7f1e59ff4e27a41e34e
//   (TI_028X_LATER_ENERGY, TI_5110_5220_LPC, TI_LATER_CHIRP, TI_INTERP)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>

// The ROM tables that Texas Instruments' TMS5220 and TMS5110A have in common.
namespace vitrine::devices::speech {

inline constexpr int kNumK = 10;
inline constexpr int kEnergyBits = 4;
inline constexpr std::array<int, kNumK> kKBits = {5, 5, 4, 4, 4, 4, 4, 3, 3, 3};

inline constexpr std::array<std::int16_t, 16> kEnergy = {0, 1, 2, 3, 4, 6, 8, 11, 16, 23, 33, 47, 63, 85, 114, 0};

inline constexpr std::array<std::array<std::int16_t, 32>, kNumK> kK5220 = {{
    {-501, -498, -497, -495, -493, -491, -488, -482, -478, -474, -469, -464, -459, -452, -445, -437,
     -412, -380, -339, -288, -227, -158, -81,  -1,   80,   157,  226,  287,  337,  379,  411,  436},
    {-328, -303, -274, -244, -211, -175, -138, -99, -59, -18, 24,  64,  105, 143, 180, 215,
     248,  278,  306,  331,  354,  374,  392,  408, 422, 435, 445, 455, 463, 470, 476, 506},
    {-441, -387, -333, -279, -225, -171, -117, -63, -9, 45, 98, 152, 206, 260, 314, 368},
    {-328, -273, -217, -161, -106, -50, 5, 61, 116, 172, 228, 283, 339, 394, 450, 506},
    {-328, -282, -235, -189, -142, -96, -50, -3, 43, 90, 136, 182, 229, 275, 322, 368},
    {-256, -212, -168, -123, -79, -35, 10, 54, 98, 143, 187, 232, 276, 320, 365, 409},
    {-308, -260, -212, -164, -117, -69, -21, 27, 75, 122, 170, 218, 266, 314, 361, 409},
    {-256, -161, -66, 29, 124, 219, 314, 409},
    {-256, -176, -96, -15, 65, 146, 226, 307},
    {-205, -132, -59, 14, 87, 160, 234, 307},
}};

inline constexpr std::array<std::uint8_t, 52> kChirp = {
    0x00, 0x03, 0x0f, 0x28, 0x4c, 0x6c, 0x71, 0x50, 0x25, 0x26, 0x4c, 0x44, 0x1a, 0x32, 0x3b, 0x13, 0x37, 0x1a,
    0x25, 0x1f, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

// interpolation shift per interpolation period (IP counts 1..7 then 0: divide by 8,8,8,4,4,2,2,1)
inline constexpr std::array<int, 8> kInterpShift = {0, 3, 3, 3, 2, 2, 1, 1};

} // namespace vitrine::devices::speech
