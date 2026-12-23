// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "mediaui/key_names.h"

namespace vitrine::frontend {

std::string key_name(const SDL_KeyboardEvent& key) {
  std::string name;
  if ((key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0) {
    name += "Ctrl+";
  }
  if ((key.mod & SDL_KMOD_ALT) != 0) {
    name += "Alt+";
  }
  if ((key.mod & SDL_KMOD_SHIFT) != 0) {
    name += "Shift+";
  }
  return name + (key.key == SDLK_KP_ENTER ? "Return" : SDL_GetKeyName(key.key));
}

} // namespace vitrine::frontend
