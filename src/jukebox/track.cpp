// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/track.h"

#include "cores/aymusic/ay_file.h"
#include "cores/aymusic/tracker.h"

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

bool is_music_file(const std::filesystem::path& file) {
  const auto e = lower_extension(file);
  return e == ".ay" || cores::ay::is_tracker_extension(e);
}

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
  if (!is_music_file(name)) {
    fail(error, name.filename().string() + ": not a music file the jukebox plays");
    return std::nullopt;
  }
  if (cores::ay::is_tracker_extension(lower_extension(name))) {
    std::string why;
    const auto m = cores::ay::parse_tracker_module(bytes, lower_extension(name), &why);
    if (!m) {
      fail(error, name.filename().string() + ": " + why);
      return std::nullopt;
    }
    Track t;
    t.path = name;
    t.core = "aymusic";
    t.title = m->title.empty() ? name.stem().string() : m->title;
    t.author = m->author;
    t.misc = m->program;
    t.length_frames = cores::ay::tracker_length(*m);
    t.fade_frames = t.length_frames != 0 ? 50 * 5 : 0;
    return std::vector<Track>{t};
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
