// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/config.h"
#include "host/media/desk/media_desk.h"
#include "host/program/single_instance.h"
#include "window/file_dialogs.h"
#include "window/media_tool.h"
#include "window/sound_player.h"

#include <SDL3/SDL.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::frontend {

// vitrine-media: one window with the media tool in it.
class MediaApp {
public:
  struct Options {
    std::vector<std::filesystem::path> files;
    bool alone = false; // a window of its own, whatever else is running
    // for screenshots: what to click (host::MediaDesk::act_all), and a picture of the window at any size, drawn off the
    // screen, after which the program ends
    std::string steps;
    std::string about; // the About window, open on this page (window/about_window.h)
    std::filesystem::path capture;
    int capture_width = 1280, capture_height = 720;
    float capture_scale = 1.0F;
  };

  explicit MediaApp(Options options);
  ~MediaApp();
  MediaApp(const MediaApp&) = delete;
  MediaApp& operator=(const MediaApp&) = delete;

  int run();

private:
  struct Interface; // the UI library's side of the window

  void make_window();
  [[nodiscard]] host::MediaDesk::Around around();
  void handle_event(SDL_Event& event);
  void take_handed_over();
  void name_window();
  void render();
  void capture();
  void save_config() const;

  Options options_;
  std::filesystem::path config_path_;
  host::Config config_;
  std::unique_ptr<host::SingleInstance> instance_;
  SDL_Window* window_ = nullptr;
  SDL_GPUDevice* device_ = nullptr;
  std::unique_ptr<FileDialogs> dialogs_;
  std::unique_ptr<SoundPlayer> sound_;
  std::unique_ptr<host::MediaDesk> desk_;
  std::unique_ptr<Interface> rml_;
  std::unique_ptr<MediaTool> tool_;
  std::vector<std::filesystem::path> dropped_;
  std::string title_;
  bool running_ = true;
};

} // namespace vitrine::frontend
