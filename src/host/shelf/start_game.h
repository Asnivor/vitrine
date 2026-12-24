// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/media/media_set.h"
#include "host/session.h"
#include "host/shelf/game_shelf.h"

#include <optional>
#include <string>

namespace vitrine::emu {
class CoreFactory;
class SettingsValues;
} // namespace vitrine::emu

namespace vitrine::host {

class Config;

// The machine a game starts on: the user's own settings for it, with the preset the game needs; or, once the user has
// changed it for this game, what they chose.
[[nodiscard]] emu::SettingsValues game_settings(const Config& config, const emu::CoreFactory& factory,
                                                const Recognised::Machine& machine,
                                                const std::optional<ShelfChoice>& choice = {});

struct FittedGame {
  emu::SettingsValues sync;
  std::string what; // what was changed, for the user: "Disk drives: 2", or the preset's label
};

// A machine that takes the game, where the one in `sync` has nowhere to put it or refuses it: the same machine with one
// setting changed (a disk interface fitted, more memory), else one of the core's other presets. Nothing when it takes
// it as it is, when none does, or when the machine can't be made at all (its firmware is missing). Each is tried by
// making the machine and inserting the game's first file.
[[nodiscard]] std::optional<FittedGame> fit_game(const emu::CoreFactory& factory, const emu::SettingsValues& sync,
                                                 const SessionOptions& options,
                                                 std::span<const std::filesystem::path> files);

// A game's files into the first slot that takes them, the first of them in and the rest queued. A game that needs its
// machine's BASIC cartridge (a Sord M5's tape) has it put in first, if the core's firmware has it and the slot is empty.
// Throws std::runtime_error when the machine has no slot for them.
MediaSetResult insert_game(Session& session, std::span<const std::filesystem::path> files);

// What is typed to load the game once the machine is on, for a Typist (host/typing/loading.h). Empty: nothing.
[[nodiscard]] std::string game_loading(Session& session, std::span<const std::filesystem::path> files);

} // namespace vitrine::host
