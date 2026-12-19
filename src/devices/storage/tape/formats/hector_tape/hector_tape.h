// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::devices {

// The Micronique Hector's cassette images, from MAME's hect_tap.cpp: `.k7` (Hector 2HR, 2HR+, HRX...)
// and `.cin` (the Interact Family Computer's, the same format), and `.for` (Forth screen dumps: 822-byte
// blocks, each after a long synchronising tone). The image is a list of byte blocks that the machine's
// ROM loader reads as a pulse-width signal: a 1 bit is one cycle of 50 samples at 44.1 kHz, a 0 bit 13+13
// samples, a synchronising cycle 38+38 samples. One TapeBlock is made per image block.
std::vector<TapeBlock> read_hector_tape(std::span<const std::uint8_t> image, std::string_view name);

} // namespace vitrine::devices
