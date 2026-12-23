// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <filesystem>
#include <string>
#include <vector>

struct SDL_Window;

namespace vitrine::frontend {

// The UI's documents, fonts and pictures: beside the program, in an installed tree's share/vitrine, or in the sources.
// Throws std::runtime_error, with what to do about it, if they are nowhere.
[[nodiscard]] std::filesystem::path find_ui_dir();

// Vitrine's programs are portable: their configurations and everything else they keep live in "userdata" beside them.
// Only where that can't be written (an installed copy under Program Files or /usr/bin) is it the per-user data folder
// (%APPDATA%\Vitrine\Vitrine, ~/.local/share/Vitrine/Vitrine). VITRINE_CONFIG names Vitrine's file outright (tests,
// side-by-side setups); another program's is then beside it, with its own name after it.
// `name`: "config" for Vitrine's.
[[nodiscard]] std::filesystem::path find_config_path(const std::string& name = "config");

void set_window_icon(SDL_Window* window, const std::filesystem::path& png);

// Starts another of Vitrine's programs ("vitrine", "vitrine-media") and lets it go its own way. Throws
// std::runtime_error if it isn't there or won't start.
void start_program(const std::string& name, const std::vector<std::string>& arguments);
// Whether it is there to be started.
[[nodiscard]] bool has_program(const std::string& name);

} // namespace vitrine::frontend
