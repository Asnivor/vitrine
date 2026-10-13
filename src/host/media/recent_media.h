// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/config.h"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// The files recently put in a machine's media slot (its tapes, its disks, its snapshots), newest
// first, kept in the config per core and per slot ("cores/<core>/recent/<slot id>") so that a file
// opened once is a click away afterwards. An entry is one file or a set chosen together (a game's
// disks: load_media_set), its paths in natural order of their names, stored as UTF-8 lines.
class RecentMedia {
public:
  static constexpr std::size_t kMax = 12;
  using Entry = std::vector<std::filesystem::path>;

  explicit RecentMedia(Config& config) : config_(config) {}

  [[nodiscard]] std::vector<Entry> list(std::string_view core_id, std::string_view slot_id) const;
  // The entry to the top (moved there if it is already listed); the oldest fall off past kMax.
  void add(std::string_view core_id, std::string_view slot_id, Entry entry);
  void remove(std::string_view core_id, std::string_view slot_id, Entry entry);

  [[nodiscard]] static std::string key(std::string_view core_id, std::string_view slot_id);

private:
  Config& config_;
};

// The list with `path` added at the top: one entry per file (on Windows, letter case aside), at most
// `max` entries. For RecentMedia and its tests.
[[nodiscard]] std::vector<std::string> add_recent(std::vector<std::string> list, const std::string& path,
                                                  std::size_t max = RecentMedia::kMax);
[[nodiscard]] bool same_media_path(std::string_view a, std::string_view b);

} // namespace vitrine::host
