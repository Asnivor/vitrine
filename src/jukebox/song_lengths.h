// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::jukebox {

// HVSC's song lengths (`DOCUMENTS/Songlengths.md5`): each SID file's songs' lengths, keyed by the whole
// file's MD5. Lines are `; /PATH/Name.sid` comments and `<md5>=m:ss[.mmm] m:ss ...`, one length a song.
class SongLengths {
public:
  // Parses a database's text; malformed lines are skipped.
  [[nodiscard]] static SongLengths parse(std::string_view text);

  // The songs' lengths in milliseconds, or nullopt if the file isn't listed.
  [[nodiscard]] std::optional<std::vector<std::uint32_t>> find(std::span<const std::uint8_t> file) const;
  [[nodiscard]] std::size_t size() const { return entries_.size(); }

private:
  struct Entry {
    std::array<std::uint8_t, 16> md5;
    std::vector<std::uint32_t> ms;
  };
  std::vector<Entry> entries_;  // sorted by md5
};

// The database for a SID file found in HVSC's tree: `Songlengths.md5` in the file's folder, an ancestor's,
// or an ancestor's `DOCUMENTS` folder (as HVSC lays itself out). Each database is read once and kept.
// Nullptr if there is none.
[[nodiscard]] const SongLengths* song_lengths_for(const std::filesystem::path& sid_file);

} // namespace vitrine::jukebox
