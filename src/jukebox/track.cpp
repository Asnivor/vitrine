// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/track.h"

#include "cores/aymusic/ay_file.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

namespace vitrine::jukebox {

namespace {

std::string lower_extension(const std::filesystem::path& p) {
  auto e = p.extension().string();
  std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return e;
}

bool fail(std::string* error, std::string why) {
  if (error != nullptr) {
    *error = std::move(why);
  }
  return false;
}

} // namespace

bool is_music_file(const std::filesystem::path& file) { return lower_extension(file) == ".ay"; }

std::optional<std::vector<Track>> tracks_in(const std::filesystem::path& file, std::string* error) {
  std::ifstream in(file, std::ios::binary);
  if (!in) {
    fail(error, "could not read " + file.string());
    return std::nullopt;
  }
  const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return tracks_in(file, bytes, error);
}

std::optional<std::vector<Track>> tracks_in(const std::filesystem::path& name, const std::vector<std::uint8_t>& bytes,
                                            std::string* error) {
  if (lower_extension(name) != ".ay") {
    fail(error, name.filename().string() + ": not a music file the jukebox plays");
    return std::nullopt;
  }
  std::string why;
  const auto f = cores::ay::parse(bytes, &why);
  if (!f) {
    fail(error, name.filename().string() + ": " + why);
    return std::nullopt;
  }
  std::vector<Track> tracks;
  for (std::size_t i = 0; i < f->songs.size(); ++i) {
    const auto& s = f->songs[i];
    Track t;
    t.path = name;
    t.core = "aymusic";
    t.song = static_cast<int>(i);
    t.title = s.name.empty() ? name.stem().string() + " " + std::to_string(i + 1) : s.name;
    t.author = f->author;
    t.misc = f->misc;
    t.length_frames = s.length_frames;
    t.fade_frames = s.fade_frames;
    tracks.push_back(std::move(t));
  }
  return tracks;
}

} // namespace vitrine::jukebox
