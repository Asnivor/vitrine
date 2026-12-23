// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/archive/archive_files.h"

#include "media/filesystems/amiga_dos/amiga_text.h"

namespace vitrine::media {
namespace {

std::pair<std::string_view, std::string_view> split_path(std::string_view path) {
  const auto slash = path.rfind('/');
  return slash == std::string_view::npos ? std::pair(std::string_view(), path)
                                         : std::pair(path.substr(0, slash), path.substr(slash + 1));
}

bool is_utf8(std::string_view text) {
  std::size_t more = 0;
  for (const char c : text) {
    const auto b = static_cast<unsigned char>(c);
    if (more > 0) {
      if ((b & 0xC0) != 0x80) {
        return false;
      }
      --more;
    } else if (b >= 0x80) {
      more = b >= 0xC2 && b < 0xE0 ? 1 : b >= 0xE0 && b < 0xF0 ? 2 : b >= 0xF0 && b < 0xF5 ? 3 : 0;
      if (more == 0) {
        return false;
      }
    } else if (b < 0x20 || b == 0x7F) {
      return false;
    }
  }
  return more == 0;
}

} // namespace

std::string archive_text(std::string_view name) {
  return is_utf8(name)
             ? std::string(name)
             : amiga_text(std::span(reinterpret_cast<const std::uint8_t*>(name.data()), name.size()));
}

std::size_t ArchiveFiles::folder(std::string_view path) {
  if (path.empty()) {
    return 0;
  }
  if (const auto it = folders_.find(path); it != folders_.end()) {
    return it->second;
  }
  const auto [parent, name] = split_path(path);
  const auto in = folder(parent);
  const auto index = nodes_.size();
  auto& node = nodes_.emplace_back();
  node.entry.name = archive_text(name);
  node.entry.folder = true;
  node.entry.where = index;
  nodes_[in].inside.push_back(index);
  folders_.emplace(path, index);
  return index;
}

void ArchiveFiles::add_folder(std::string_view path, std::string date) {
  if (!path.empty()) {
    nodes_[folder(path)].entry.date = std::move(date);
  }
}

void ArchiveFiles::add(std::string_view path, std::uint64_t size, std::string date, Read read) {
  const auto [parent, name] = split_path(path);
  const auto in = folder(parent);
  const auto index = nodes_.size();
  auto& node = nodes_.emplace_back();
  node.entry.name = name.empty() ? "(no name)" : archive_text(name);
  node.entry.size = size;
  node.entry.date = std::move(date);
  node.entry.where = index;
  node.read = std::move(read);
  nodes_[in].inside.push_back(index);
  ++count_;
}

std::vector<FileEntry> ArchiveFiles::list(const FileEntry* folder) const {
  std::vector<FileEntry> out;
  const auto at = folder != nullptr ? static_cast<std::size_t>(folder->where) : 0;
  if (at < nodes_.size()) {
    for (const auto i : nodes_[at].inside) {
      out.push_back(nodes_[i].entry);
    }
  }
  return out;
}

FileData ArchiveFiles::read(const FileEntry& file) const {
  const auto at = static_cast<std::size_t>(file.where);
  return at < nodes_.size() && nodes_[at].read ? nodes_[at].read() : FileData{};
}

} // namespace vitrine::media
