// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "window/program_files.h"

#include "host/media/image_tool.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <fstream>
#include <optional>
#include <stdexcept>
#include <system_error>

namespace vitrine::frontend {
namespace {

namespace fs = std::filesystem;

std::optional<fs::path> find_program(const std::string& name) {
  const char* base = SDL_GetBasePath();
  if (base == nullptr) {
    return std::nullopt;
  }
#ifdef _WIN32
  const auto file = name + ".exe";
#else
  const auto& file = name;
#endif
  const auto here = host::to_path(base);
  // beside this one; or, in a build folder, in its own component's
  for (const auto& folder : {here, here / "../frontend", here / "../mediaapp"}) {
    std::error_code none;
    if (fs::is_regular_file(folder / file, none)) {
      return (folder / file).lexically_normal();
    }
  }
  return std::nullopt;
}

} // namespace

fs::path find_ui_dir() {
  if (const char* base = SDL_GetBasePath()) {
    // beside the program (Windows, portable), or an installed tree's share/vitrine (Linux)
    for (const auto& dir : {fs::path(base) / "ui", fs::path(base) / "../share/vitrine/ui"}) {
      if (fs::exists(dir / "theme.rcss")) {
        return dir.lexically_normal();
      }
    }
  }
  const fs::path source(VITRINE_SOURCE_UI_DIR);
  if (!source.empty() && fs::exists(source / "theme.rcss")) {
    return source;
  }
  // a build folder copied elsewhere: its source tree is gone
  throw std::runtime_error("could not find the ui/ directory beside the program.\n\n"
                           "A build folder only runs where it was built. For a copy that runs anywhere, "
                           "use the folder made by scripts/package.ps1 or scripts/package.sh (in dist/).");
}

fs::path find_config_path(const std::string& name) {
  const auto file = name + ".json";
  if (const char* given = SDL_getenv("VITRINE_CONFIG"); given != nullptr && *given != 0) {
    const fs::path path(given);
    return name == "config" ? path : path.parent_path() / (path.stem().string() + "-" + file);
  }
  fs::path per_user;
  if (char* pref = SDL_GetPrefPath("Vitrine", "Vitrine")) {
    per_user = fs::path(pref) / file;
    SDL_free(pref);
  }
  if (const char* base = SDL_GetBasePath()) {
    const auto dir = fs::path(base) / "userdata";
    std::error_code ec;
    fs::create_directories(dir, ec);
    const auto probe = dir / ".write-test";
    const bool writable = !ec && std::ofstream(probe).good();
    fs::remove(probe, ec);
    if (writable) {
      const auto config = dir / file;
      // The first portable run takes over the settings of an earlier per-user install.
      if (!fs::exists(config, ec) && !per_user.empty() && fs::exists(per_user, ec)) {
        fs::copy_file(per_user, config, ec);
      }
      return config;
    }
  }
  return per_user.empty() ? fs::path(file) : per_user;
}

void set_window_icon(SDL_Window* window, const fs::path& png) {
  if (SDL_Surface* icon = IMG_Load(png.string().c_str())) {
    SDL_SetWindowIcon(window, icon); // the title bar, the taskbar and Alt+Tab
    SDL_DestroySurface(icon);
  }
}

bool has_program(const std::string& name) { return find_program(name).has_value(); }

void start_program(const std::string& name, const std::vector<std::string>& arguments) {
  const auto path = find_program(name);
  if (!path) {
    throw std::runtime_error(name + " isn't beside this program");
  }
  std::vector<std::string> all{host::to_utf8(*path)};
  all.insert(all.end(), arguments.begin(), arguments.end());
  std::vector<const char*> pointers;
  for (const auto& a : all) {
    pointers.push_back(a.c_str());
  }
  pointers.push_back(nullptr);
  const auto properties = SDL_CreateProperties();
  SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER,
                         const_cast<void*>(static_cast<const void*>(pointers.data())));
  SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
  SDL_Process* process = SDL_CreateProcessWithProperties(properties);
  SDL_DestroyProperties(properties);
  if (process == nullptr) {
    throw std::runtime_error("could not start " + name + ": " + SDL_GetError());
  }
  SDL_DestroyProcess(process); // only what is known of it here: the program goes on
}

} // namespace vitrine::frontend
