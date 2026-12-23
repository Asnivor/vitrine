// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <SDL3/SDL.h>

#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::frontend {

// SDL hands out UTF-8 paths; std::filesystem::path needs telling (u8path() is deprecated in C++20).
[[nodiscard]] inline std::filesystem::path path_from_utf8(const char* utf8) {
  return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(utf8)));
}

// The OS's own open / save dialogs (SDL3). SDL may report the choice from another thread, so results
// are queued and delivered on the main loop by pump().
class FileDialogs {
public:
  struct Filter {
    std::string name;     // "ZX Spectrum tape"
    std::string pattern;  // "tzx;tap" (SDL syntax: extensions separated by ';', or "*")
  };
  using Done = std::function<void(const std::filesystem::path& chosen)>;  // not called if cancelled
  using DoneMany = std::function<void(std::vector<std::filesystem::path> chosen)>;

  explicit FileDialogs(SDL_Window* window) : window_(window) {}

  void open(std::vector<Filter> filters, const std::filesystem::path& start, Done done);
  // The same, choosing any number of files (Ctrl/Shift-click).
  void open_many(std::vector<Filter> filters, const std::filesystem::path& start, DoneMany done);
  void save(std::vector<Filter> filters, const std::filesystem::path& start, Done done);
  void open_folder(const std::filesystem::path& start, Done done);

  // Runs the callbacks of dialogs that have finished. Call once per loop.
  void pump();

private:
  struct Request {
    FileDialogs* owner;
    std::vector<Filter> filters;
    std::vector<SDL_DialogFileFilter> sdl_filters;
    std::string start;
    DoneMany done;
  };
  static void SDLCALL on_result(void* userdata, const char* const* files, int filter);

  SDL_Window* window_;
  std::mutex mutex_;
  std::vector<std::pair<DoneMany, std::vector<std::filesystem::path>>> ready_;
};

} // namespace vitrine::frontend
