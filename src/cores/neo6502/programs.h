// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::neo6502 {

[[nodiscard]] bool is_stick_image(std::span<const std::uint8_t> bytes);

// A stick with these files whose program starts by itself. nullopt if none of them is a program.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> stick_with(std::span<const emu::NamedFile> files);

} // namespace vitrine::neo6502
