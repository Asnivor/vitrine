// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::jukebox {

// One piece of music the jukebox can play: a song of a music file, played by the core that plays
// that format (docs/jukebox.md §2).
struct Track {
  std::filesystem::path path;  // the file it comes from
  std::string core;            // the core that plays it ("aymusic")
  int song = 0;                // its song within the file: the core's media position
  std::string title;
  std::string author;
  std::string misc;            // the file's other text: often the game, the year, who ripped it
  std::uint32_t length_frames = 0;  // 0: not known (the player stops on silence or at its limit)
  std::uint32_t fade_frames = 0;
  int frame_rate = 50;
};

// The tracks in a music file the jukebox knows how to play, or nullopt (with `error`) if it doesn't.
[[nodiscard]] std::optional<std::vector<Track>> tracks_in(const std::filesystem::path& file,
                                                          std::string* error = nullptr);
// The same, from bytes already read (`name` gives the format by its extension).
[[nodiscard]] std::optional<std::vector<Track>> tracks_in(const std::filesystem::path& name,
                                                          const std::vector<std::uint8_t>& bytes,
                                                          std::string* error = nullptr);

// Whether a file's extension is one the jukebox plays.
[[nodiscard]] bool is_music_file(const std::filesystem::path& file);

} // namespace vitrine::jukebox
