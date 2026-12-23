// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/filesystems/filing_system.h"

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::media {

// The files of an archive in their folders, made from their paths. A second file of the same name is a file of its own.
class ArchiveFiles final : public FilingSystem {
public:
  using Read = std::function<FileData()>;

  explicit ArchiveFiles(std::string name) : name_(std::move(name)), nodes_(1) {}

  // `path`: '/' between folders, safe already (devices::archive_path). `read` is called each time the file is wanted.
  void add(std::string_view path, std::uint64_t size, std::string date, Read read);
  void add_folder(std::string_view path, std::string date = {});

  [[nodiscard]] std::size_t count() const { return count_; } // of files
  [[nodiscard]] std::string name() const override { return name_; }
  [[nodiscard]] std::vector<FileEntry> list(const FileEntry* folder) const override;
  [[nodiscard]] FileData read(const FileEntry& file) const override;

private:
  struct Node {
    FileEntry entry;
    Read read;
    std::vector<std::size_t> inside; // a folder's
  };
  std::size_t folder(std::string_view path);

  std::string name_;
  std::vector<Node> nodes_; // the first is the top
  std::map<std::string, std::size_t, std::less<>> folders_;
  std::size_t count_ = 0;
};

// A name in an archive, which may be in UTF-8 or in the machine's own characters, as UTF-8.
[[nodiscard]] std::string archive_text(std::string_view name);

} // namespace vitrine::media
