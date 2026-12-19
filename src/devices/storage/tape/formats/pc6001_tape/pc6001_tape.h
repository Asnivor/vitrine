// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::devices {

std::vector<TapeBlock> read_pc6001_tape(std::span<const std::uint8_t> image, std::string_view name, bool short_leader);

} // namespace vitrine::devices
