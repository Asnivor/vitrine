// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::trs80 {

// A TRS-80 .cas image: the bytes of a tape, not its signal. The Model I's Level I and Level II tapes
// and the Model III's 500-baud tapes use the slow format (a signal pulse then a data pulse for each
// bit, 250 or 500 baud); the Model III's and 4's fast format is one tone a bit (1500 baud). MAME's
// trs_cas.cpp is the reference. The signal becomes one tape block of pulses in 3.5 MHz T-states, `speed` times as fast.
[[nodiscard]] bool is_trs80_cas(std::span<const std::uint8_t> data, bool& model_iii);
[[nodiscard]] std::vector<devices::TapeBlock> read_trs80_cas(std::span<const std::uint8_t> data,
                                                             double speed = 1.0);

} // namespace vitrine::cores::trs80
