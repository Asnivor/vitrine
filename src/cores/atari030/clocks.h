// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::cores::atari030 {

// Everything on both boards counts one master clock, the 32.084988 MHz crystal (Hatari clocks_timings.c,
// ATARI_TT_PAL_MCLK and ATARI_FALCON_PAL_MCLK). The parts they share with the ST count a quarter of it.
constexpr std::int64_t kMasterClock = 32084988;
constexpr int kBoardTicks = 4;
constexpr int kBoardClock = static_cast<int>(kMasterClock / kBoardTicks);
constexpr std::int64_t kMfpClock = 2457600; // the MFPs' own crystal

} // namespace vitrine::cores::atari030
