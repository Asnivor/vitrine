// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <span>

namespace vitrine::cores::mz {

// Sharp monitor files and sampled recordings, in the deck's 3.5 MHz timebase.
std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> image, bool fast = false);

} // namespace vitrine::cores::mz
