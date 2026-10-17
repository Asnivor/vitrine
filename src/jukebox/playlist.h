// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::jukebox {

// A song picked for a playlist: which song of which .ay file (its bytes kept, so the playlist doesn't
// depend on the file staying where it was).
struct PlaylistEntry {
  std::string file_name;           // the file it came from, as shown
  std::vector<std::uint8_t> file;  // that file's bytes
  int song = 0;
  std::string title;               // shown, and the song's name in the saved .ay
};

// One .ay file holding the playlist's songs in order, each with its own memory (blocks two songs share
// are stored once). The author is the songs' own if they all share one, else "Various"; the misc text
// is `name`. nullopt with `error` if an entry isn't a song of an .ay file, or the songs' memory is too
// big for one .ay file (its pointers reach about 64K).
[[nodiscard]] std::optional<std::vector<std::uint8_t>> build_playlist(const std::vector<PlaylistEntry>& entries,
                                                                      const std::string& name,
                                                                      std::string* error = nullptr);

} // namespace vitrine::jukebox
