// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine {

// A zip archive in memory.
class ZipReader {
public:
  struct Entry {
    std::string name; // as the archive has it, '/' between folders
    std::uint64_t size = 0;
    bool folder = false;
    bool encrypted = false;
  };

  // Copies `data`, so a temporary is fine. Throws std::runtime_error if it is not a zip archive.
  explicit ZipReader(std::span<const std::byte> data);
  explicit ZipReader(std::vector<std::byte>&& data); // the same without the copy: a CD is hundreds of megabytes
  ~ZipReader();
  ZipReader(const ZipReader&) = delete;
  ZipReader& operator=(const ZipReader&) = delete;

  [[nodiscard]] std::vector<std::string> names() const;
  [[nodiscard]] std::vector<Entry> entries() const; // in the same order
  // Exact name. nullopt if absent; throws on a corrupt entry.
  [[nodiscard]] std::optional<std::vector<std::byte>> read(std::string_view name) const;
  // By its place in entries(); throws on a corrupt entry.
  [[nodiscard]] std::vector<std::byte> read_at(std::size_t index) const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// The names in a zip archive on the disk, of which only the list at its end is read. Empty if it is no zip archive.
[[nodiscard]] std::vector<std::string> zip_file_names(const std::filesystem::path& path);

} // namespace vitrine
