// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/types.h"
#include "frontend/bezel.h"
#include "host/video/film_look.h"

#include <SDL3/SDL.h>

#include <filesystem>
#include <memory>

namespace vitrine::frontend {

// A machine's picture as a window would show it (scaled, on its monitor, with the monitor's lettering), drawn off the
// screen at any size and read back: for filming a recording again (docs/re-shoot.md). Needs no window.
class FilmedPicture {
public:
  // `rmlui_running`: the program's own interface has started RmlUi; this must then outlive it. Otherwise this starts
  // and stops it. Throws with a message for the user.
  FilmedPicture(SDL_GPUDevice* device, const std::filesystem::path& ui_dir, bool rmlui_running);
  ~FilmedPicture();
  FilmedPicture(const FilmedPicture&) = delete;
  FilmedPicture& operator=(const FilmedPicture&) = delete;

  // `monitor` is the machine's (null: it has none).
  void set_look(const host::FilmLook& look, const BezelModel* monitor);
  // The picture filmed, valid until the next call.
  [[nodiscard]] emu::VideoView film(const emu::VideoView& video);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// A graphics device for a program without a window (vitrine-cli).
class FilmDevice {
public:
  FilmDevice();
  ~FilmDevice();
  FilmDevice(const FilmDevice&) = delete;
  FilmDevice& operator=(const FilmDevice&) = delete;
  [[nodiscard]] SDL_GPUDevice* get() const { return device_; }

private:
  SDL_GPUDevice* device_ = nullptr;
};

// The ui/ folder: beside the program, in an installed tree's share/vitrine, or the source tree's. Throws if there is
// none.
[[nodiscard]] std::filesystem::path find_ui_dir();

} // namespace vitrine::frontend
