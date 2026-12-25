// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// The APF Imagination Machine's cassette images (README.md): .cas and .cpf, the bytes of BASIC's one block, and .apt,
// the same after a leader of FFh bytes that FEh ends. Throws TapeFormatError.
[[nodiscard]] std::vector<TapeBlock> read_apf_tape(std::span<const std::uint8_t> image, std::string_view name);

} // namespace vitrine::devices
