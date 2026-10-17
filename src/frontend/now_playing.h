// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Rml {
class Context;
}

namespace vitrine::frontend {

// The jukebox window beside the AY player's screen: what is playing and the transport (previous,
// restart, play/pause, next, the song's time); the file's songs; saving the file and exporting a song
// to audio; and a playlist built from any files' songs, played, saved as one .ay, or exported.
// The work is the App's and the jukebox's; this only shows it.
class NowPlaying {
public:
  struct Callbacks {
    std::function<void(int song)> play;  // a song of the file
    std::function<void()> previous;
    std::function<void()> next;
    std::function<void()> restart;       // the song from its start
    std::function<void()> toggle_pause;
    std::function<void()> save_as;       // the file as it is
    std::function<void()> export_song;   // the song as audio (WAV, FLAC, MP3...)
    std::function<void(int song)> add_to_playlist;  // -1: every song of the file
    std::function<void()> playlist_play;
    std::function<void(int entry)> playlist_remove;
    std::function<void(int entry)> playlist_up;
    std::function<void()> playlist_save;    // as one .ay
    std::function<void()> playlist_export;  // as one recording
    std::function<void()> playlist_clear;
    std::function<void()> find_music;    // find the music in a game's tape or disk
    // the channels in the mix (0-2: the AY's A-C, 3: the beeper)
    std::function<void(int channel)> toggle_mute;
    std::function<void(int channel, int step)> change_level;  // step in percent, + or -
    std::function<void(int channel)> reset_level;
  };
  struct Channel {
    std::string name;   // "A", "Beeper"
    int level = 100;    // percent
    bool muted = false;
    bool changed = false;  // not at its default: Reset shows
  };
  struct View {
    std::string title;    // the song's name
    std::string author;
    std::string misc;     // the file's other text: often the game and year
    std::string file;     // the file's name
    std::string position; // "Track 3 of 9"
    std::string time;     // "1:23 / 3:00"
    float progress = 0;   // 0-1 through the song (0 when its length is not known)
    bool playing = false;
    std::vector<std::string> songs;
    int current = -1;
    bool empty = true;    // nothing in yet
    std::vector<std::string> playlist;  // "Title · from File.ay"
    std::vector<Channel> channels;
  };

  NowPlaying(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~NowPlaying();
  NowPlaying(const NowPlaying&) = delete;
  NowPlaying& operator=(const NowPlaying&) = delete;

  void show(const View& view);
  void hide();
  [[nodiscard]] bool is_open() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
