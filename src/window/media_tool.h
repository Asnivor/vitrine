// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/media/desk/media_desk.h"

#include <SDL3/SDL.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace Rml {
class Context;
}

namespace vitrine::frontend {

// The media tool's window (docs/media-library.md): the disks, tapes, hard disks and CDs that are open, the files on
// them with a look at each, copying between them, converting them, and blank media. host::MediaDesk does the work; this
// only shows it and passes on what is clicked, dragged and typed.
class MediaTool {
public:
  // Over Vitrine's screens, with a button to close it; or the whole of a window of its own.
  enum class Place : std::uint8_t { Over, Alone };
  // `desk` outlives it.
  MediaTool(Rml::Context* context, const std::filesystem::path& ui_dir, host::MediaDesk& desk, Place place);
  ~MediaTool();
  MediaTool(const MediaTool&) = delete;
  MediaTool& operator=(const MediaTool&) = delete;

  void open();
  void close(); // what is open in it stays so
  void raise();
  // The About window, in a window of its own only: Vitrine has its own way to it.
  void open_about(const std::string& page = "about");
  [[nodiscard]] bool is_open() const;
  void update(); // once a loop
  // True: the key was the desk's. False: it is the text field's, or nobody's.
  bool key(const SDL_KeyboardEvent& key);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
