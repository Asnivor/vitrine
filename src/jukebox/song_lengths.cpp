// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/song_lengths.h"

#include "common/md5.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace vitrine::jukebox {

namespace {

int hex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool md5_of_hex(std::string_view s, std::array<std::uint8_t, 16>& out) {
  if (s.size() != 32) {
    return false;
  }
  for (std::size_t i = 0; i < 16; ++i) {
    const int hi = hex(s[2 * i]), lo = hex(s[2 * i + 1]);
    if (hi < 0 || lo < 0) {
      return false;
    }
    out[i] = static_cast<std::uint8_t>(hi << 4 | lo);
  }
  return true;
}

// "m:ss" or "m:ss.mmm" (older lists add an attribute in brackets, "(G)", ignored).
std::optional<std::uint32_t> length_ms(std::string_view t) {
  if (const auto p = t.find('('); p != std::string_view::npos) {
    t = t.substr(0, p);
  }
  const auto colon = t.find(':');
  if (colon == std::string_view::npos || colon == 0) {
    return std::nullopt;
  }
  std::uint32_t minutes = 0, seconds = 0, ms = 0;
  for (const char c : t.substr(0, colon)) {
    if (c < '0' || c > '9') return std::nullopt;
    minutes = minutes * 10 + static_cast<std::uint32_t>(c - '0');
  }
  auto rest = t.substr(colon + 1);
  const auto dot = rest.find('.');
  for (const char c : rest.substr(0, dot)) {
    if (c < '0' || c > '9') return std::nullopt;
    seconds = seconds * 10 + static_cast<std::uint32_t>(c - '0');
  }
  if (dot != std::string_view::npos) {
    std::uint32_t scale = 100;
    for (const char c : rest.substr(dot + 1)) {
      if (c < '0' || c > '9') return std::nullopt;
      ms += static_cast<std::uint32_t>(c - '0') * scale;
      scale /= 10;
    }
  }
  return (minutes * 60 + seconds) * 1000 + ms;
}

} // namespace

SongLengths SongLengths::parse(std::string_view text) {
  SongLengths db;
  std::size_t at = 0;
  while (at < text.size()) {
    auto end = text.find('\n', at);
    if (end == std::string_view::npos) {
      end = text.size();
    }
    auto line = text.substr(at, end - at);
    at = end + 1;
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    const auto eq = line.find('=');
    if (line.empty() || line[0] == ';' || line[0] == '[' || eq == std::string_view::npos) {
      continue;
    }
    Entry e;
    if (!md5_of_hex(line.substr(0, eq), e.md5)) {
      continue;
    }
    auto lengths = line.substr(eq + 1);
    while (!lengths.empty()) {
      const auto space = lengths.find(' ');
      const auto token = lengths.substr(0, space);
      if (!token.empty()) {
        e.ms.push_back(length_ms(token).value_or(0));
      }
      if (space == std::string_view::npos) {
        break;
      }
      lengths = lengths.substr(space + 1);
    }
    if (!e.ms.empty()) {
      db.entries_.push_back(std::move(e));
    }
  }
  std::sort(db.entries_.begin(), db.entries_.end(), [](const Entry& a, const Entry& b) { return a.md5 < b.md5; });
  return db;
}

std::optional<std::vector<std::uint32_t>> SongLengths::find(std::span<const std::uint8_t> file) const {
  std::array<std::uint8_t, 16> key{};
  if (!md5_of_hex(md5_hex(std::as_bytes(file)), key)) {
    return std::nullopt;
  }
  const auto it = std::lower_bound(entries_.begin(), entries_.end(), key,
                                   [](const Entry& e, const std::array<std::uint8_t, 16>& k) { return e.md5 < k; });
  if (it == entries_.end() || it->md5 != key) {
    return std::nullopt;
  }
  return it->ms;
}

const SongLengths* song_lengths_for(const std::filesystem::path& sid_file) {
  static std::mutex mutex;
  static std::map<std::filesystem::path, std::unique_ptr<SongLengths>> loaded;  // nullptr: looked, none there
  std::error_code ec;
  auto dir = std::filesystem::absolute(sid_file, ec).parent_path();
  if (ec) {
    return nullptr;
  }
  const std::lock_guard lock(mutex);
  for (int depth = 0; depth < 8 && !dir.empty(); ++depth) {
    for (const auto& candidate : {dir / "Songlengths.md5", dir / "DOCUMENTS" / "Songlengths.md5"}) {
      if (const auto it = loaded.find(candidate); it != loaded.end()) {
        if (it->second != nullptr) {
          return it->second.get();
        }
        continue;
      }
      std::ifstream in(candidate, std::ios::binary);
      if (!in) {
        loaded.emplace(candidate, nullptr);
        continue;
      }
      const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      auto db = std::make_unique<SongLengths>(SongLengths::parse(text));
      return loaded.emplace(candidate, std::move(db)).first->second.get();
    }
    const auto parent = dir.parent_path();
    if (parent == dir) {
      break;
    }
    dir = parent;
  }
  return nullptr;
}

} // namespace vitrine::jukebox
