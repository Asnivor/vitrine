// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/settings.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Rml {
class Context;
}

namespace vitrine::frontend {

// The Re-shoot window (Movie > Re-shoot a movie; docs/re-shoot.md): a movie, the looks it can be filmed in, each shown
// on a frame of the movie itself, and the videos being made. The work is App's (app_reshoot.cpp); this only shows it.
class ReshootTool {
public:
  struct Callbacks {
    std::function<void()> choose_movie;
    std::function<void(std::size_t look)> toggle; // to be made, or not
    std::function<void(std::size_t look)> show;   // in the large picture
    std::function<void(int seconds)> move;        // the preview on by this much (negative: back)
    // A page's settings edited; `start_from`: the page's preset chosen (Page::presets).
    std::function<void(const std::string& page, const emu::SettingsValues& values)> changed;
    std::function<void(const std::string& page, const std::string& preset)> start_from;
    std::function<void(int end)> mark; // the video begins (0) or ends (1) where the preview is; 2: the whole movie
    std::function<void()> add_chapter; // where the preview is
    std::function<void(std::size_t chapter, const std::string& title)> name_chapter;
    std::function<void(std::size_t chapter)> remove_chapter;
    std::function<void(std::size_t chapter)> show_chapter;
    std::function<void()> make;
    std::function<void()> cancel; // the videos still to be made
    std::function<void()> open_folder;
    std::function<void()> close;
  };
  struct Look {
    std::string name, description, size;
    std::filesystem::path picture; // a PNG, or empty while there is none yet
    bool chosen = false;
    bool shown = false;
  };
  struct Chapter {
    std::string time, title;
  };
  struct Job {
    std::string name, state; // "Waiting", "43%", "Done", or what went wrong
    int percent = 0;
  };
  // A tab of settings beside the looks: one's own look, the machine's, the video file's.
  struct Page {
    std::string id, title, note;
    emu::SettingsValues values;
    std::vector<std::string> fields = {}; // the keys shown (empty: all)
    std::string model = {};               // the machine's, for the settings that only some models have
    std::vector<emu::SettingOption> presets = {};
    std::string preset = {}; // the one that the values are the same as
  };
  struct View {
    std::string movie;   // its name; empty: none chosen
    std::string details; // the machine and the length
    std::string time;    // where the preview is
    bool seeking = false;
    std::string range; // the stretch of the movie that goes into the videos
    bool whole = true;
    std::vector<Chapter> chapters;
    std::filesystem::path picture; // the look shown, large
    bool tall = false;             // it is higher than it is wide
    std::vector<Look> looks;
    std::vector<Job> jobs;
    bool can_make = false;
    bool making = false;
    std::string note;
  };

  ReshootTool(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~ReshootTool();
  ReshootTool(const ReshootTool&) = delete;
  ReshootTool& operator=(const ReshootTool&) = delete;

  void set_view(const View& view);
  // Anew only when something else than this window changed them.
  void set_pages(std::vector<Page> pages);
  void open();
  void close();
  [[nodiscard]] bool is_open() const;
  void raise();

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
