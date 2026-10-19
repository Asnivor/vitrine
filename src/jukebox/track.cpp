// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/track.h"

#include "cores/jukebox/ay_file.h"
#include "cores/jukebox/sid_file.h"
#include "cores/jukebox/tracker.h"
#include "cores/jukebox/vgm.h"
#include "jukebox/song_lengths.h"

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
  return e == ".ay" || e == ".sid" || e == ".vgm" || e == ".vgz" || cores::ay::is_tracker_extension(e);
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
  if (cores::sid::looks_like_sid(bytes)) {
    // a SID tune: a track a song, each as long as HVSC's song lengths say (the file has none), with a short fade
    // for the songs that loop
    std::string why;
    const auto tune = cores::sid::parse_sid(bytes, &why);
    if (!tune) {
      fail(error, name.filename().string() + ": " + why);
      return std::nullopt;
    }
    std::optional<std::vector<std::uint32_t>> lengths;
    if (const auto* db = song_lengths_for(name)) {
      lengths = db->find(bytes);
    }
    std::vector<Track> tracks;
    for (int i = 0; i < tune->songs; ++i) {
      Track t;
      t.path = name;
      t.core = "jukebox";
      t.song = i;
      t.title = (tune->name.empty() ? name.stem().string() : tune->name) +
                (tune->songs > 1 ? " (" + std::to_string(i + 1) + ")" : std::string());
      t.author = tune->author;
      t.misc = tune->released;
      if (lengths && static_cast<std::size_t>(i) < lengths->size() && (*lengths)[static_cast<std::size_t>(i)] != 0) {
        t.length_frames = ((*lengths)[static_cast<std::size_t>(i)] * 50 + 500) / 1000;
        t.fade_frames = 50 * 3;
      }
      tracks.push_back(std::move(t));
    }
    return tracks;
  }
  if (const auto e = lower_extension(name); e == ".vgm" || e == ".vgz") {
    // a VGM register log: one track, as long as its log, with a fade into the loop if it has one
    std::string why;
    const auto log = cores::vgm::parse(bytes, &why);
    if (!log) {
      fail(error, name.filename().string() + ": " + why);
      return std::nullopt;
    }
    Track t;
    t.path = name;
    t.core = "jukebox";
    t.title = !log->title.empty() ? log->title : !log->game.empty() ? log->game : name.stem().string();
    t.author = log->author;
    t.misc = log->game + (log->system.empty() ? "" : " (" + log->system + ")");
    t.length_frames = (log->total_samples + cores::vgm::kSampleRate / 50 - 1) / (cores::vgm::kSampleRate / 50);
    t.fade_frames = log->loop_at != 0 && t.length_frames != 0 ? 50 * 5 : 0;
    return std::vector<Track>{t};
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
    t.core = "jukebox";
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
    t.core = "jukebox";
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
