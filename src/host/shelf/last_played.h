// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/settings.h"

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::host {

class Config;

// What the user played last: the machine, as it was set up, and what was in it. The start screen offers it again
// ("Continue"). It is kept in the configuration, under "launcher/continue".
struct LastPlayed {
  std::string core;
  std::string title;         // the game's
  std::string sync_settings; // canonical JSON (SettingsValues::to_json)
  bool game = false;         // started as a game: its files are `files` of the first entry, and the slots are found again
  // A slot's id, and the files in it, the one that is in first.
  std::vector<std::pair<std::string, std::vector<std::filesystem::path>>> media;
};

void keep_last_played(Config& config, const LastPlayed& last);
// Nothing where none was kept, its machine isn't known any more or one of its files is gone.
[[nodiscard]] std::optional<LastPlayed> last_played(const Config& config, const emu::CoreFactory* (*find)(std::string_view));
// Its settings; the machine's own defaults for what this version doesn't know.
[[nodiscard]] emu::SettingsValues settings_of(const LastPlayed& last, const emu::CoreFactory& factory);

// "Amiga 500": the model as the start screen names it, or the system where there is but one.
[[nodiscard]] std::string machine_label(const emu::CoreFactory& factory, const emu::SettingsValues& sync);

} // namespace vitrine::host
