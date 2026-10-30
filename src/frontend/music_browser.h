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

// The jukebox's "Music found" window (docs/jukebox.md §5): what a scan of a tape, disk or snapshot
// found playing on the AY, each tune with how it plays back and whether it can be an .ay; the user
// listens, picks, and saves the chosen ones as .ay or renders them. The scanning and saving are the
// jukebox's (jukebox/rip); this only shows them.
class MusicBrowser {
public:
  struct Callbacks {
    std::function<void()> stop;             // stop scanning, keeping what was found
    std::function<void(int)> play;          // listen to a tune (in the jukebox)
    std::function<void(int)> toggle;        // tick or untick a tune
    std::function<void()> save_ay;          // the ticked tunes, as one .ay
    std::function<void()> open_in_player;   // the same, then opened in the jukebox's player
    std::function<void(const std::string& format)> render;  // the ticked tunes, as audio ("wav", "flac")
    std::function<void()> open_folder;      // where they are saved
    std::function<void()> close;
  };
  struct Tune {
    std::string title;   // "Tune 1, 2:25 into the game"
    std::string detail;  // "player &F000, bank 4 · plays back the same (100%)"
    bool exportable = false;  // can be an .ay
    bool selected = false;
  };
  struct View {
    std::string media;   // what was scanned
    bool scanning = false;
    std::string status;  // "Scanning: 0:42 of the game, 1 tune so far" / "Found 2 tunes" / why none
    std::vector<Tune> tunes;
    bool can_play = false;  // the jukebox is open to play them in
    std::string folder;     // where saving goes
    std::string save_as = ".ay";  // what Save writes: ".ay", ".vgz" (a VGM log), ".sid"
  };

  MusicBrowser(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~MusicBrowser();
  MusicBrowser(const MusicBrowser&) = delete;
  MusicBrowser& operator=(const MusicBrowser&) = delete;

  // Shows the window with this view, or updates it if it is open.
  void show(const View& view);
  void close();
  [[nodiscard]] bool is_open() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
