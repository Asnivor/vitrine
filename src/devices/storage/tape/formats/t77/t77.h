// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::devices {
[[nodiscard]] std::vector<TapeBlock> read_t77(std::span<const std::uint8_t> image);
} // namespace vitrine::devices
