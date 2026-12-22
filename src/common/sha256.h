// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <span>
#include <string>

namespace vitrine {

// Lower-case hex SHA-256 (FIPS 180-4) of `data`: for checking a downloaded program against the digest published for it.
[[nodiscard]] std::string sha256_hex(std::span<const std::byte> data);

} // namespace vitrine
