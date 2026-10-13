// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "frontend/viewer_frame.h"

#include <SDL3/SDL.h>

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

// The picture viewer (click the box art): a game's pictures - its box art, other inlays, its media
// scans - full-window, to be read. Wheel zooms about the pointer, dragging pans, a double click
// switches between fitted and actual size, ‹ › or the arrow keys step through them, and Esc, a right
// click or a click beside the picture closes it.
class PictureViewer {
public:
  struct Picture {
    std::filesystem::path file;
    int width = 0;  // pixels (0: unknown, taken as square)
    int height = 0;
    std::string caption;  // "Box art", "Media scan 2"...
  };

  PictureViewer(Rml::Context* context, SDL_Window* window, const std::filesystem::path& ui_dir,
                std::function<void()> closed);
  ~PictureViewer();
  PictureViewer(const PictureViewer&) = delete;
  PictureViewer& operator=(const PictureViewer&) = delete;

  void open(std::vector<Picture> pictures, std::size_t first);
  void close();
  [[nodiscard]] bool is_open() const;
  // Back in front of every other document (the menu bar pulls itself forward when it shows).
  void raise();
  // Its input while open: true if the event is the viewer's (the machine and hotkeys don't see it).
  bool handle_event(const SDL_Event& event);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
