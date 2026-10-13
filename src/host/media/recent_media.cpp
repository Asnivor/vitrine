// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/recent_media.h"

#include <algorithm>
#include <cctype>

namespace vitrine::host {

namespace {

std::string to_utf8(const std::filesystem::path& path) {
  const auto u8 = path.lexically_normal().u8string();
  return {u8.begin(), u8.end()};
}

std::filesystem::path from_utf8(const std::string& s) {
  return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

} // namespace

bool same_media_path(std::string_view a, std::string_view b) {
#ifdef _WIN32
  // Windows file names ignore case (ASCII is enough to catch the same file typed two ways)
  return std::ranges::equal(a, b, [](unsigned char x, unsigned char y) {
    return std::tolower(x) == std::tolower(y) || ((x == '/' || x == '\\') && (y == '/' || y == '\\'));
  });
#else
  return a == b;
#endif
}

std::vector<std::string> add_recent(std::vector<std::string> list, const std::string& path, std::size_t max) {
  std::erase_if(list, [&](const std::string& p) { return same_media_path(p, path); });
  list.insert(list.begin(), path);
  if (list.size() > max) {
    list.resize(max);
  }
  return list;
}

std::string RecentMedia::key(std::string_view core_id, std::string_view slot_id) {
  return "cores/" + std::string(core_id) + "/recent/" + std::string(slot_id);
}

std::vector<std::filesystem::path> RecentMedia::list(std::string_view core_id, std::string_view slot_id) const {
  std::vector<std::filesystem::path> out;
  for (const auto& s : config_.get_string_list(key(core_id, slot_id))) {
    out.push_back(from_utf8(s));
  }
  return out;
}

void RecentMedia::add(std::string_view core_id, std::string_view slot_id, const std::filesystem::path& path) {
  const auto k = key(core_id, slot_id);
  config_.set_string_list(k, add_recent(config_.get_string_list(k), to_utf8(path)));
}

void RecentMedia::remove(std::string_view core_id, std::string_view slot_id, const std::filesystem::path& path) {
  const auto k = key(core_id, slot_id);
  auto list = config_.get_string_list(k);
  const auto target = to_utf8(path);
  std::erase_if(list, [&](const std::string& p) { return same_media_path(p, target); });
  config_.set_string_list(k, list);
}

} // namespace vitrine::host
