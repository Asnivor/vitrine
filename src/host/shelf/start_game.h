// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/media/media_set.h"
#include "host/shelf/game_shelf.h"

namespace vitrine::emu {
class CoreFactory;
class SettingsValues;
} // namespace vitrine::emu

namespace vitrine::host {

class Config;
class Session;

// The machine a game starts on: the user's own settings for it, with the preset the game needs; or, once the user has
// changed it for this game, what they chose.
[[nodiscard]] emu::SettingsValues game_settings(const Config& config, const emu::CoreFactory& factory,
                                                const Recognised::Machine& machine,
                                                const std::optional<ShelfChoice>& choice = {});

// A game's files into the first slot that takes them, the first of them in and the rest queued. Throws
// std::runtime_error when the machine has no slot for them.
MediaSetResult insert_game(Session& session, std::span<const std::filesystem::path> files);

} // namespace vitrine::host
