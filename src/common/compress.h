// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine {

// Compressed streams, in one place (miniz underneath): gzip files (.vgz, SAD version 2...) and zlib
// streams (RZX, CSW's Z-RLE). Zip archives are a container, not a stream: host/state/codec has them.

// A gzip member's header ("\x1F\x8B", deflate).
[[nodiscard]] bool is_gzip(std::span<const std::uint8_t> d);
// The first gzip member's contents (any size), or nullopt if it isn't gzip or doesn't inflate.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> gunzip(std::span<const std::uint8_t> d);
// Only its first `size` bytes (all of them if there are fewer), for a look at the start of a large file.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> gunzip_start(std::span<const std::uint8_t> d, std::size_t size);

// A zlib stream's contents, or nullopt if it doesn't inflate.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> zlib_inflate(std::span<const std::uint8_t> d);
// The same into a buffer of known size: the bytes written, or nullopt if it doesn't inflate (or
// doesn't fit).
[[nodiscard]] std::optional<std::size_t> zlib_inflate_into(std::span<const std::uint8_t> d, std::span<std::uint8_t> out);
// A zlib stream of `d`, at the best compression; nullopt only if compressing fails.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> zlib_deflate(std::span<const std::uint8_t> d);
// A gzip file of `d` (one member, best compression): a .vgz; nullopt only if compressing fails.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> gzip(std::span<const std::uint8_t> d);

} // namespace vitrine
