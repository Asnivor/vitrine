// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/playlist.h"

#include "cores/aymusic/ay_file.h"

namespace vitrine::jukebox {

std::optional<std::vector<std::uint8_t>> build_playlist(const std::vector<PlaylistEntry>& entries, const std::string& name,
                                                        std::string* error) {
  auto fail = [&](std::string why) -> std::optional<std::vector<std::uint8_t>> {
    if (error != nullptr) {
      *error = std::move(why);
    }
    return std::nullopt;
  };
  if (entries.empty()) {
    return fail("the playlist is empty");
  }
  if (entries.size() > 256) {
    return fail("an .ay file holds at most 256 songs");
  }
  cores::ay::File out;
  out.misc = name;
  std::optional<std::string> author;
  bool various = false;
  for (const auto& e : entries) {
    const auto f = cores::ay::parse(e.file);
    if (!f || e.song < 0 || static_cast<std::size_t>(e.song) >= f->songs.size()) {
      return fail(e.file_name + ": no song " + std::to_string(e.song + 1) + " in it");
    }
    auto song = f->songs[static_cast<std::size_t>(e.song)];
    if (!e.title.empty()) {
      song.name = e.title;
    }
    out.songs.push_back(std::move(song));
    if (!author) {
      author = f->author;
    } else if (*author != f->author) {
      various = true;
    }
    out.player_version = std::max(out.player_version, f->player_version);
  }
  out.author = various ? std::string("Various") : author.value_or("");
  std::string why;
  auto bytes = cores::ay::write(out, &why);
  if (!bytes) {
    return fail("the songs' memory is too big for one .ay file (" + why + "): save fewer at a time");
  }
  return bytes;
}

} // namespace vitrine::jukebox
