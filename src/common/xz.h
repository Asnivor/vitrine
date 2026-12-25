// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine {

// Unpacks an .xz file of one LZMA2 stream without other filters, as `xz` makes them. Throws std::runtime_error if it is
// damaged, asks for more than `most` bytes, or needs what this hasn't. Its checksums aren't compared.
[[nodiscard]] std::vector<std::uint8_t> unpack_xz(std::span<const std::uint8_t> packed, std::size_t most);

} // namespace vitrine
