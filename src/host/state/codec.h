// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/types.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// zstd, as BizHawk uses for state lumps and rewind. Level 1 is fast enough for every-frame rewind
// capture; files use a higher level.
[[nodiscard]] std::vector<std::byte> zstd_compress(std::span<const std::byte> data, int level);
// Throws std::runtime_error on corrupt input.
[[nodiscard]] std::vector<std::byte> zstd_decompress(std::span<const std::byte> data);
// Decompresses into `out` (resized), reusing its capacity: the rewind path, which runs every frame.
void zstd_decompress_into(std::span<const std::byte> data, std::vector<std::byte>& out);

// Encodes a core framebuffer as PNG (RGB, alpha dropped).
[[nodiscard]] std::vector<std::byte> encode_png(const emu::VideoView& video);

// A zip archive built in memory. Entries are stored (already-compressed data, e.g. .zst lumps,
// as BizHawk does) or deflated (text).
class ZipWriter {
public:
  ZipWriter();
  ~ZipWriter();
  ZipWriter(const ZipWriter&) = delete;
  ZipWriter& operator=(const ZipWriter&) = delete;

  void add(std::string_view name, std::span<const std::byte> data, bool deflate);
  void add_text(std::string_view name, std::string_view text);
  [[nodiscard]] std::vector<std::byte> finish();

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

class ZipReader {
public:
  // Copies `data`, so a temporary is fine. Throws std::runtime_error if it is not a zip archive.
  explicit ZipReader(std::span<const std::byte> data);
  ~ZipReader();
  ZipReader(const ZipReader&) = delete;
  ZipReader& operator=(const ZipReader&) = delete;

  [[nodiscard]] std::vector<std::string> names() const;
  // Exact name. nullopt if absent; throws on a corrupt entry.
  [[nodiscard]] std::optional<std::vector<std::byte>> read(std::string_view name) const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

[[nodiscard]] inline std::span<const std::byte> as_bytes(std::string_view s) {
  return std::as_bytes(std::span(s.data(), s.size()));
}

[[nodiscard]] inline std::string to_string(std::span<const std::byte> bytes) {
  return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

} // namespace vitrine::host
