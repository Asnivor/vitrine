// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <span>

namespace vitrine::cores::thomson {

// Convert the medium into the signal at the computer end of the recorder cable,
// in the shared tape deck's 3.5 MHz units. Only the TO recorder contains a demodulator.
std::vector<devices::TapeBlock> cassette(std::span<const std::uint8_t> bytes, bool mo, bool waveform);

} // namespace vitrine::cores::thomson
