// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "window/ui_fonts.h"

#include <RmlUi/Core.h>
#include <SDL3/SDL.h>

#include <stdexcept>
#include <string>

namespace vitrine::frontend {

void load_ui_fonts(const std::filesystem::path& ui_dir) {
  for (const char* face :
       {"Inter-Regular.ttf", "Inter-Medium.ttf", "Inter-SemiBold.ttf", "Inter-Bold.ttf", "InterDisplay-Bold.ttf"}) {
    const auto path = (ui_dir / "fonts" / "inter" / face).string();
    if (!Rml::LoadFontFace(path, face == std::string("Inter-Regular.ttf"))) {
      throw std::runtime_error("could not load font " + path);
    }
  }
  // the bezels' lettering (bezel.h): a condensed grotesque for the monitors, a wide one for the TV
  // and an even-width one for bytes in the media tool
  for (const char* face : {"anton/Anton-Regular.ttf", "jetbrains-mono/JetBrainsMono-Regular.ttf"}) {
    const auto path = (ui_dir / "fonts" / face).string();
    if (!Rml::LoadFontFace(path, false)) {
      SDL_Log("Vitrine: could not load font %s", path.c_str());
    }
  }
}

} // namespace vitrine::frontend
