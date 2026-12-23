// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <SDL3/SDL.h>

#include <string>

namespace vitrine::frontend {

// A key as host::MediaDesk::key() takes it: "Ctrl+Shift+Z", "Down". A Mac's Command counts as Ctrl.
[[nodiscard]] std::string key_name(const SDL_KeyboardEvent& key);

} // namespace vitrine::frontend
