// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/blitter.cpp

#pragma once

#include "cores/neo6502/memory.h"

#include <cstdint>

namespace vitrine::neo6502 {

// The firmware's block copies. An address is a page (0x00: the 65C02's memory; 0x80, 0x81: the picture; 0x90: the
// object memory) and 16 bits. Each returns the call's error byte.
[[nodiscard]] std::uint8_t blit(Memory& memory, int from_page, int from, int to_page, int to, int size);
[[nodiscard]] std::uint8_t blit_area(Memory& memory, int action, int source, int target);
[[nodiscard]] std::uint8_t blit_image(Memory& memory, int action, int source, int x, int y, int format);

} // namespace vitrine::neo6502
