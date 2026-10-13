// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/recent_media.h"

#include "host/media/media_set.h"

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

// An entry's stored form: its paths in natural order of their names, one per line.
std::string encode(RecentMedia::Entry entry) {
  std::ranges::stable_sort(entry, [](const std::filesystem::path& a, const std::filesystem::path& b) {
    const auto an = to_utf8(a.filename());
    const auto bn = to_utf8(b.filename());
    return natural_less(an, bn) || (!natural_less(bn, an) && to_utf8(a) < to_utf8(b));
  });
  std::string out;
  for (const auto& p : entry) {
    out += (out.empty() ? "" : "\n") + to_utf8(p);
  }
  return out;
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

std::vector<RecentMedia::Entry> RecentMedia::list(std::string_view core_id, std::string_view slot_id) const {
  std::vector<Entry> out;
  for (const auto& s : config_.get_string_list(key(core_id, slot_id))) {
    Entry entry;
    for (std::size_t at = 0; at <= s.size();) {
      const auto end = std::min(s.find('\n', at), s.size());
      if (end > at) {
        entry.push_back(from_utf8(s.substr(at, end - at)));
      }
      at = end + 1;
    }
    if (!entry.empty()) {
      out.push_back(std::move(entry));
    }
  }
  return out;
}

void RecentMedia::add(std::string_view core_id, std::string_view slot_id, Entry entry) {
  if (entry.empty()) {
    return;
  }
  const auto k = key(core_id, slot_id);
  config_.set_string_list(k, add_recent(config_.get_string_list(k), encode(std::move(entry))));
}

void RecentMedia::remove(std::string_view core_id, std::string_view slot_id, Entry entry) {
  const auto k = key(core_id, slot_id);
  auto list = config_.get_string_list(k);
  const auto target = encode(std::move(entry));
  std::erase_if(list, [&](const std::string& p) { return same_media_path(p, target); });
  config_.set_string_list(k, list);
}

} // namespace vitrine::host
