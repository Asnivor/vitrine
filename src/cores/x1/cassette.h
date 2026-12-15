// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::cores::x1 {

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> image, std::string_view name);

} // namespace vitrine::cores::x1
