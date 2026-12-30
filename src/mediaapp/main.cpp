// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// vitrine-media [files]...
//   --new                  a window of its own, even if one is open already
//   --do "row:3,convert"   clicks through it (docs/vitrine-media.md)
//   --capture <file.png>   saves a picture of the window, and ends
//   --capture-size 3840x2160@2  ...of this size and display scaling (default 1280x720@1)

#include "mediaapp/media_app.h"

#include <cstdio>
#include <exception>
#include <stdexcept>
#include <string>
#include <string_view>

// SDL's own main: on Windows a program without a console, whose arguments come in UTF-8
#include <SDL3/SDL_main.h>

namespace {

vitrine::frontend::MediaApp::Options parse(int argc, char** argv) {
  vitrine::frontend::MediaApp::Options options;
  bool names_only = false;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    const auto value = [&] {
      if (++i >= argc) {
        throw std::runtime_error("option " + std::string(arg) + " needs a value");
      }
      return argv[i];
    };
    if (names_only || !arg.starts_with("--")) {
      options.files.push_back(vitrine::frontend::path_from_utf8(argv[i]));
    } else if (arg == "--") {
      names_only = true;
    } else if (arg == "--new") {
      options.alone = true;
    } else if (arg == "--do") {
      options.steps = value();
    } else if (arg == "--about") {
      options.about = value();
    } else if (arg == "--capture") {
      options.capture = vitrine::frontend::path_from_utf8(value());
    } else if (arg == "--capture-size") {
      const auto* text = value();
      const int got =
          std::sscanf(text, "%dx%d@%f", &options.capture_width, &options.capture_height, &options.capture_scale);
      if (got < 2 || options.capture_width < 320 || options.capture_height < 240 || options.capture_width > 8192 ||
          options.capture_height > 8192 || !(options.capture_scale >= 0.5F && options.capture_scale <= 8.0F)) {
        throw std::runtime_error("--capture-size expects a size such as 3840x2160@2");
      }
    } else {
      throw std::runtime_error("unknown option " + std::string(arg));
    }
  }
  return options;
}

} // namespace

int main(int argc, char** argv) {
  try {
    vitrine::frontend::MediaApp app(parse(argc, argv));
    return app.run();
  } catch (const std::exception& e) {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Vitrine Media: %s", e.what());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Vitrine Media", e.what(), nullptr);
    return 1;
  }
}
