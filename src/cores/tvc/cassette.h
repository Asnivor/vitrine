// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::tvc {

// The TVC's cassette image (the .cas format TOSEC uses): a 144-byte header carrying the type, the
// payload's size and the autostart flag, then the payload. Converted to the tape deck's blocks as
// MAME's tvc_cas.cpp makes the waveform: a 2 s pause, FSK pilot, sync, the header block, then the
// data sectors, each byte sent as a pulse at 1812 Hz (bit 0) or 2577 Hz (bit 1).
[[nodiscard]] std::vector<devices::TapeBlock> read_tvc_cas(std::span<const std::uint8_t> image);

} // namespace vitrine::cores::tvc
