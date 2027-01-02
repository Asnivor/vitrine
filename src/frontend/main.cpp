// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/app.h"
#include "window/file_dialogs.h"

#include <SDL3/SDL_main.h>

#include <charconv>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

// Options for development and automated screenshots:
//   --core <id>       start that core directly instead of showing the launcher
//   --pause-at <N>    open the pause overlay once the machine reaches frame N
//   --lua <script.lua>   run a Lua script alongside the machine (client.exit() closes Vitrine)
//   --pause-screen settings[:<tab>] | machine[:<page id>] | view | media | states:save | states:load | menu:<name>
//   --drag-window <id>:<dx>,<dy>  at the --pause-at frame, instead of pausing: drags that floating window (tape, disk,
//   keyboard, art) by
//                     its bar, through the UI's own input (never the system's), as a test of dragging
//                     ...and open that screen over the pause menu
//   --choose-core <id>   select that machine on the start screen
//   --find-music <file>  scan a tape, disk or snapshot for its music and show what's found
//   --panel firmware[:end|:missing]  open firmware, at the bottom of both lists or with only what is missing (also
//   accepts --search)
//   --game <file>        start this game on the machine it is for (repeatable: a game's disks)
//   --media-tool <file>  open the media tool with this image ("": with none; repeatable), and
//   --media-tool-do "row:3,convert,format:1"  do these there (docs/media-library.md)
//   --drop <file>        as if the file were dropped onto the window (repeatable)
//   --click-keys <frame>:<control>|<control>...  from that frame, clicks those on-screen keys (one each 12 frames)
//                     through the UI's own input (never the system's), as a test of the on-screen keyboard
//   --show-bar 1         keep the menu bar showing while running (as a mouse move does), for screenshots
//   --capture <file.png> save the window's own rendering (no screen grab needed), then exit
//   --capture-at <ms>    ...this long after start (default 3000)
//   --tab <N>            ...with Tab pressed so often just before, through the UI's own input
vitrine::frontend::App::Options parse_options(int argc, char** argv) {
  vitrine::frontend::App::Options options;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (i + 1 >= argc) {
      throw std::runtime_error("option " + std::string(arg) + " needs a value");
    }
    const std::string_view value = argv[++i];
    if (arg == "--core") {
      options.core = value;
    } else if (arg == "--lua") {
      options.lua_script = vitrine::frontend::path_from_utf8(std::string(value).c_str());
    } else if (arg == "--game") {
      options.games.push_back(vitrine::frontend::path_from_utf8(std::string(value).c_str()));
    } else if (arg == "--drop") {
      options.drop.push_back(vitrine::frontend::path_from_utf8(std::string(value).c_str()));
    } else if (arg == "--panel") {
      if (value == "firmware" || value == "firmware:end" || value == "firmware:one" ||
          value == "firmware:missing") {
        options.firmware_one = value == "firmware:one";
        options.firmware_end = value == "firmware:end";
        options.firmware_missing = value == "firmware:missing";
        options.show_firmware = true;
      } else if (value == "debug") {
        options.show_debug_tools = true;
      } else {
        throw std::runtime_error("--panel expects firmware, firmware:one, firmware:end or debug");
      }
    } else if (arg == "--beam") {
      options.beam = std::stod(std::string(value));
    } else if (arg == "--shelf") {
      options.show_shelf = true;
      if (!value.empty()) {
        options.shelf_folders.push_back(vitrine::frontend::path_from_utf8(std::string(value).c_str()));
      }
    } else if (arg == "--choose-core") {
      options.choose_core = value;
    } else if (arg == "--about") {
      options.about = value.empty() ? "about" : value;
    } else if (arg == "--media-tool") {
      options.media_tool = true; // given several times: several files
      if (!value.empty()) {
        options.media_tool_files.push_back(vitrine::frontend::path_from_utf8(std::string(value).c_str()));
      }
    } else if (arg == "--media-tool-do") {
      options.media_tool_do = value;
    } else if (arg == "--find-music") {
      options.find_music = value;
    } else if (arg == "--capture") {
      options.capture = vitrine::frontend::path_from_utf8(std::string(value).c_str());
    } else if (arg == "--capture-at") {
      std::uint64_t n = 0;
      const auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), n);
      if (ec != std::errc{} || ptr != value.data() + value.size()) {
        throw std::runtime_error("--capture-at expects milliseconds");
      }
      options.capture_at_ms = n;
    } else if (arg == "--pause-screen") {
      options.pause_screen = value;
    } else if (arg == "--tab") {
      options.tab = std::atoi(std::string(value).c_str());
    } else if (arg == "--drag-window") {
      options.drag_window = value;
    } else if (arg == "--click-keys") {
      options.click_keys = value;
    } else if (arg == "--bezel") {
      options.bezel = value;
    } else if (arg == "--search") {
      options.search = value;
    } else if (arg == "--show-bar") {
      options.show_bar = value != "0";
    } else if (arg == "--pause-at") {
      std::uint64_t n = 0;
      const auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), n);
      if (ec != std::errc{} || ptr != value.data() + value.size()) {
        throw std::runtime_error("--pause-at expects a frame number");
      }
      options.pause_at = n;
    } else {
      throw std::runtime_error("unknown option " + std::string(arg));
    }
  }
  return options;
}

} // namespace

int main(int argc, char** argv) {
  try {
    vitrine::frontend::App app(parse_options(argc, argv));
    return app.run();
  } catch (const std::exception& e) {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Vitrine: %s", e.what());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Vitrine", e.what(), nullptr);
    return 1;
  }
}
