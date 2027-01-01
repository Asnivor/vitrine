// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine {

// An archive in memory: zip, 7z, RAR, LHA, and a file packed by gzip, bzip2 or xz (or a tar of files inside one). A
// recording in AIFF or FLAC counts as an archive too, with one file: the same sound as a WAV.
class ArchiveReader {
public:
  struct Entry {
    std::string name; // as the archive has it, '/' between folders and after a folder's name
    std::uint64_t size = 0;
    bool folder = false;
    bool encrypted = false;
  };

  // Copies `data`, so a temporary is fine. `name` is the archive's own: a file packed alone gets its name from it.
  // Throws std::runtime_error if it is no archive.
  explicit ArchiveReader(std::span<const std::byte> data, std::string_view name = {});
  explicit ArchiveReader(std::vector<std::byte>&& data, std::string_view name = {}); // the same without the copy
  ~ArchiveReader();
  ArchiveReader(const ArchiveReader&) = delete;
  ArchiveReader& operator=(const ArchiveReader&) = delete;

  // When it holds only more archives (and texts and pictures about them), their files become its own, named
  // "inner.zip/file". Whether they did.
  bool open_inner();

  [[nodiscard]] std::vector<std::string> names() const;
  [[nodiscard]] const std::vector<Entry>& entries() const;
  // Exact name; "inner.zip/file" is found before open_inner() too. nullopt if absent; throws on a damaged entry, or one with a password.
  [[nodiscard]] std::optional<std::vector<std::byte>> read(std::string_view name) const;
  [[nodiscard]] std::vector<std::byte> read_at(std::size_t index) const; // by its place in entries()

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// The files that a Macintosh adds to an archive for each of its own ("__MACOSX/._tape.wav"), which hold no file.
[[nodiscard]] bool is_macintosh_extra(std::string_view name);

// "zip", "7z"...: what the names of archives end in.
[[nodiscard]] std::span<const std::string_view> archive_extensions();

// Whether a file's name ends as an archive's does.
[[nodiscard]] bool has_archive_name(std::string_view name);

} // namespace vitrine
