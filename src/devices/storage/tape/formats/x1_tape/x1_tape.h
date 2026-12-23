// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::devices {

// The Sharp X1's packed samples: `.tap` with its rate first (or "TAPE" and a heading), and `.cas` as runs; any other
// name goes to the shared reader.
[[nodiscard]] std::vector<TapeBlock> read_x1_tape(std::span<const std::uint8_t> image, std::string_view name);

} // namespace vitrine::devices
